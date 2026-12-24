// Lettering on the panels and in the window: the logic writes labels in capitals. (Plain JavaScript, no Qt.)

const KEEP = {}
for (const w of ["CV", "LFO", "LP", "BP", "HP", "GR", "EQ", "SC", "FM", "AM", "VCO", "VCA", "VCF", "PWM", "LPG", "XY", "BPM", "FX", "ST", "DJ", "BD", "SD", "CP", "CH", "OH", "PC", "ADSR", "AD", "AR", "SR", "SVF", "HPF", "LPF"]) KEEP[w] = w
Object.assign(KEEP, { HZ: "Hz", KHZ: "kHz", DB: "dB", MS: "ms", "FM.RT": "FM ratio", "V/OCT": "V/oct" })
/** CAPITAL lettering as a sentence: "PITCH ENV" -> "Pitch env", "FM CV" stays. Text with small letters is left alone. */
export function sentence(text) {
    let first = true
    return String(text).split(" ").map(w => {
        const start = first
        if (/[A-Za-z]/.test(w)) first = false
        if (/^[·:|\-]$/.test(w)) first = true
        const up = w.toUpperCase()
        if (KEEP[up]) return KEEP[up]
        if (w !== up || !/[A-Z]{2}/.test(w)) return w
        const low = w.toLowerCase()
        return start && !/^\d/.test(low) ? low.replace(/[a-z]/, c => c.toUpperCase()) : low
    }).join(" ")
}
/** A module's name from its panel title ("wave shelf", "lfo"). */
export function moduleName(title) { return sentence(String(title).toUpperCase()) }
