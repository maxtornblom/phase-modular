#include "PatchLoader.h"

#include <phase/Semantics.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

using namespace phase;

namespace
{
constexpr const char* kLaneNames[kDrumLanes] = { "kick", "snare", "clap", "chh", "ohh", "perc" };

void readNotePattern(const QJsonObject& p, NotePattern& out)
{
    out.length = std::clamp(p["length"].toInt(16), 1, kMaxSteps);
    const auto steps = p["steps"].toArray();
    for (int i = 0; i < steps.size() && i < kMaxSteps; ++i)
    {
        const auto s = steps[i].toObject();
        Step st;
        st.w = (float) s["w"].toDouble(0);
        st.deg = s["deg"].toInt(0);
        st.oct = s["oct"].toInt(0);
        st.len = s["len"].toInt(1);
        st.acc = s["acc"].toBool(false);
        st.tie = s["tie"].toBool(false);
        st.rat = std::clamp(s["rat"].toInt(1), 1, 4);
        st.slide = s["slide"].toBool(false);
        out.steps.push_back(st);
    }
}

void readDrumPattern(const QJsonObject& p, DrumPattern& out)
{
    out.length = std::clamp(p["length"].toInt(16), 1, kMaxSteps);
    const auto lanes = p["lanes"].toObject();
    for (int l = 0; l < kDrumLanes; ++l)
    {
        const auto lane = lanes[kLaneNames[l]].toObject();
        auto& dst = out.lanes[(size_t) l];
        const auto w = lane["w"].toArray();
        const auto v = lane["v"].toArray();
        for (int i = 0; i < w.size() && i < kMaxSteps; ++i) dst.w[(size_t) i] = (float) w[i].toDouble(0);
        for (int i = 0; i < v.size() && i < kMaxSteps; ++i) dst.v[(size_t) i] = (float) v[i].toDouble(0);
    }
}

bool readModule(const QJsonObject& m, ModuleSnapshot& ms)
{
    ms.id = m["id"].toString().toStdString();
    if (ms.id.empty()) return false;
    ms.type = moduleTypeFromName(m["type"].toString().toStdString());
    const auto params = m["params"].toObject();
    for (auto it = params.begin(); it != params.end(); ++it)
    {
        const std::string k = it.key().toStdString();
        if (it->isBool()) ms.params.emplace_back(k, ParamValue { it->toBool() });
        else if (it->isDouble()) ms.params.emplace_back(k, ParamValue { it->toDouble() });
        else if (it->isString()) ms.params.emplace_back(k, ParamValue { it->toString().toStdString() });
    }
    const auto pat = m["pattern"].toObject();
    const auto kind = pat["kind"].toString();
    if (kind == "notes") { NotePattern np; readNotePattern(pat, np); ms.pattern = std::move(np); }
    else if (kind == "drums") { DrumPattern dp; readDrumPattern(pat, dp); ms.pattern = std::move(dp); }
    return true;
}
} // namespace

LoadedPatch loadPatchFile(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
    {
        LoadedPatch r;
        r.error = "cannot open " + path;
        return r;
    }
    return loadPatchJson(f.readAll());
}

LoadedPatch loadPatchJson(const QByteArray& json)
{
    LoadedPatch r;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) { r.error = "bad JSON: " + pe.errorString(); return r; }
    const auto p = doc.object();
    auto& s = r.snapshot;
    s.bpm = std::clamp(p["bpm"].toDouble(128), 20.0, 400.0);
    s.swing = p["swing"].toDouble(0);
    s.groove = p["groove"].toDouble(0);
    s.key = p["key"].toInt(9);
    s.scale = p["scale"].toString("minor").toStdString();
    const auto harmony = p["harmony"].toObject();
    s.progression.clear();
    for (const auto& d : harmony["progression"].toArray()) s.progression.push_back(d.toInt(0));
    if (s.progression.empty()) s.progression.push_back(0);
    s.barsPerChord = std::max(1, harmony["barsPerChord"].toInt(2));
    const auto master = p["master"].toObject();
    s.master.volume = master["volume"].toDouble(0.8);
    s.master.lowcut = master["lowcut"].toDouble(25);
    s.master.highcut = master["highcut"].toDouble(18000);
    s.master.drive = master["drive"].toDouble(0.1);
    s.master.glue = master["glue"].toDouble(0.4);
    for (const auto& mv : p["modules"].toArray())
    {
        ModuleSnapshot ms;
        if (readModule(mv.toObject(), ms)) s.modules.push_back(std::move(ms));
    }
    const auto song = p["song"].toObject();
    s.song.enabled = song["enabled"].toBool(false);
    for (const auto& pv : song["parts"].toArray())
    {
        const auto part = pv.toObject();
        SongPartSnapshot sp;
        sp.id = part["id"].toString().toStdString();
        sp.name = part["name"].toString().toStdString();
        sp.bars = std::clamp(part["bars"].toInt(8), 1, 128);
        for (const auto& m : part["muted"].toArray()) sp.muted.push_back(m.toString().toStdString());
        sp.scene = std::max(0, part["scene"].toInt(0));
        for (const auto& rv : part["ramp"].toArray())
        {
            const auto r = rv.toObject();
            sp.ramp.push_back({ std::max(0, r["step"].toInt(0)), std::max(0, r["scene"].toInt(0)) });
        }
        s.song.parts.push_back(std::move(sp));
    }
    // knob automation: [{ module, param, points: [{ step (16ths from the song start), v, hold? }] }]
    for (const auto& av : song["automation"].toArray())
    {
        const auto a = av.toObject();
        AutoLaneSnapshot lane;
        lane.module = a["module"].toString().toStdString();
        lane.param = a["param"].toString().toStdString();
        if (lane.module.empty() || lane.param.empty()) continue;
        for (const auto& ptv : a["points"].toArray())
        {
            const auto pt = ptv.toObject();
            const double step = pt["step"].toDouble(std::nan("")), v = pt["v"].toDouble(std::nan(""));
            if (!std::isfinite(step) || !std::isfinite(v)) continue;
            lane.points.push_back({ std::max(0.0, step), v, pt["hold"].toBool(false) });
            if (lane.points.size() >= 4096) break;
        }
        std::stable_sort(lane.points.begin(), lane.points.end(), [](const AutoPointSnapshot& x, const AutoPointSnapshot& y) { return x.step < y.step; });
        if (!lane.points.empty()) s.song.automation.push_back(std::move(lane));
    }
    for (const auto& sv : p["scenes"].toArray())
    {
        SceneSnapshot ss;
        for (const auto& mv : sv.toObject()["modules"].toArray())
        {
            ModuleSnapshot ms;
            if (readModule(mv.toObject(), ms)) ss.modules.push_back(std::move(ms));
        }
        s.scenes.push_back(std::move(ss));
    }
    for (const auto& cv : p["cables"].toArray())
    {
        const auto c = cv.toObject();
        CableSnapshot cs;
        cs.id = c["id"].toString().toStdString();
        cs.from = { c["from"].toObject()["module"].toString().toStdString(), c["from"].toObject()["port"].toString().toStdString() };
        cs.to = { c["to"].toObject()["module"].toString().toStdString(), c["to"].toObject()["port"].toString().toStdString() };
        s.cables.push_back(std::move(cs));
    }
    // drawn cables: every cable of the rack (`rackCables`), not the resolved ones the engine plays
    const bool drawn = p.contains("rackCables") || p.contains("rev"); // (a live text says so when they are as before)
    for (const auto& cv : (drawn ? p["rackCables"] : p["cables"]).toArray()) r.cables.append(cv.toObject().toVariantMap());
    for (const auto& lv : p["layout"].toArray()) r.layout.append(lv.toObject().toVariantMap());
    r.values = p["values"].toObject().toVariantMap();
    r.patterns = p["patterns"].toObject().toVariantMap();
    r.racks = p["racks"].toArray().toVariantList();
    r.rackView = p["rackView"].toString("main");
    r.mixer = p["mixer"].toObject().toVariantMap();
    r.quiet = p["quiet"].toObject().toVariantMap();
    r.arrange = p["arrange"].toObject().toVariantMap();
    r.master = p["master"].toObject().toVariantMap();
    r.notes = p["notes"].toArray().toVariantList();
    r.globals = p["globals"].toObject().toVariantMap();
    r.harmony = p["harmony"].toObject().toVariantMap();
    r.hasChain = p["hasChain"].toBool(false);
    r.rev = p["rev"].toInt();
    for (const auto& name : p["same"].toArray()) r.same.append(name.toString());
    r.ok = true;
    return r;
}
