.pragma library

// Qt already maps logical units to the display backing scale. Keep the
// denser Mac controls and their layout calculations in the same units.
const mac = Qt.platform.os==="osx"
const uiSize = mac ? 13 : 14
const keyHeight = mac ? 29 : 34
const commandWidth = mac ? 29 : 32
const rowHeight = mac ? 26 : 32
const pathHeight = mac ? 29 : 35
const tabHeight = mac ? 30 : 36
const titleHeight = mac ? 52 : 55
const toolbarHeight = mac ? 43 : 56
const panelHeight = mac ? 36 : 41
const compactRowHeight = mac ? 25 : 30
const keyPadding = mac ? 20 : 24
const keySize = mac ? 12 : 13

// Use fonts available on the platform for both the text and its metrics.
const uiFont = mac ? Qt.application.font.family : "Lato"
const codeFont = mac ? "Menlo" : "DejaVu Sans Mono"

// Give each of the twelve visible paths its own ink. Imported themes
// can still provide a shorter palette, including a single pen.
const extraInks = ["#f58e76","#65cdd5","#d6a5f8","#e3d178","#88d488","#b4bed2"]
const graphite = {Window:"#1b1f24",WindowBorder:"#25272d",Toolbar:"#45464e",FG1:"#dce0e5",
                  SystemAccentColor:"#ffbc61",graph:["#e6ba7c","#80bdec","#77d1ab","#e38db9","#b9c783","#9f9feb"].concat(extraInks),pen:1.7}
const finishes = {
    "Graphite": {},
    "Blue steel": {Window:"#14202a",WindowBorder:"#223645",Toolbar:"#354b60",FG1:"#dee9ef",
                   SystemAccentColor:"#90d7f7",graph:["#87d5fc","#efbd72","#70ddbd","#d29ecc","#a9bfdb","#a69aeb"].concat(extraInks)},
    "Bronze": {Window:"#201e1b",WindowBorder:"#39332d",Toolbar:"#524940",FG1:"#ece4d9",
               SystemAccentColor:"#ffc387",graph:["#ffc589","#97c3ed","#a4d5a5","#dda2b7","#ccb6a0","#a89df4"].concat(extraInks)}
}
// Pilot lamps are separate from the printed cap.
const utility = {top:"#535964", bottom:"#30343c", edge:"#747b85", ink:"#f5f7fa"}
const command = {top:"#ece5d0", bottom:"#b6b09f", edge:"#dcd5bf", ink:"#191d21"}
const primary = {top:"#b5e1cb", bottom:"#78b5a1", edge:"#a1d3bb", ink:"#10241f"}
const danger  = {top:"#88423b", bottom:"#502724", edge:"#bd7062", ink:"#fff1e7"}
const idle    = {top:"#33373d", bottom:"#2e3137", edge:"#44484f", ink:"#a1a6ae"}

// The cap has a bright diffuser. Its History counterpart needs readable
// ink even over the amber selection and a tint quiet enough for long runs.
const incoming = {marker:"↓", ink:"#70d7ff", even:"#112129", odd:"#182932", light:"#00c0ff"}
const outgoing = {marker:"↑", ink:"#ff91b4", even:"#24191f", odd:"#2b2127", light:"#ff1d6d"}

// Ref identity is independent of upstream status. Only the checkout gets
// the mint check and ring. Amber stays available for the review selection.
const checkout = {ink:"#a2ffda", face:"#194d40", edge:"#579d84", ring:"#80f1c4"}
const remote = {ink:"#acd6ef", face:"#1d303b", edge:"#3e5e72"}
const branch = {ink:"#e1d9c3", face:"#302f2a", edge:"#5f5d52"}
const tag = {ink:"#d7c5ec", face:"#302a3b", edge:"#64557d"}

const lightDefaults={pullLight:incoming.light,pushLight:outgoing.light,pilotLight:"#ff5d02"}

function validLight(value) { return /^#[0-9a-f]{6}$/i.test(value) }
function light(prefs,key) {
    return validLight(prefs[key]) ? prefs[key].toLowerCase() : lightDefaults[key]
}

// Compute once per settings change. Protect arrow contrast over the
// brightest row (the review selection) even for dark custom LED colors.
function direction(value,standard) {
    if (value===standard.light) return standard
    const c=Qt.color(value)
    function linear(n) { return n<=0.04045 ? n/12.92 : Math.pow((n+0.055)/1.055,2.4) }
    function luminance(ink) { return .2126*linear(ink.r)+.7152*linear(ink.g)+.0722*linear(ink.b) }
    let ink=c
    for (let i=0;i<5 && luminance(ink)<0.42;++i)
        ink=Qt.tint(ink,"#40ffffff")
    return {marker:standard.marker,light:value,ink:ink,
            even:Qt.tint("#101515",Qt.alpha(c,.08)),odd:Qt.tint("#171d1d",Qt.alpha(c,.08))}
}

function shell(prefs) {
    const skin=Object.assign({},graphite,finishes[prefs.finish || "Graphite"] || {},prefs.themeOverrides || {})
    skin.pilotLight=light(prefs,"pilotLight")
    skin.incoming=direction(light(prefs,"pullLight"),incoming)
    skin.outgoing=direction(light(prefs,"pushLight"),outgoing)
    return skin
}
