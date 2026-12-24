.pragma library

const graphite = {Window:"#1b1f24",WindowBorder:"#25272d",Toolbar:"#45464e",FG1:"#dce0e5",
                  SystemAccentColor:"#ffbc61",graph:["#ffb650","#81c8f3","#84d3b0","#d48dbd","#d6c496","#b09bff"],pen:1.7}
const finishes = {
    "Graphite": {},
    "Blue steel": {Window:"#14202a",WindowBorder:"#223645",Toolbar:"#354b60",FG1:"#dee9ef",
                   SystemAccentColor:"#90d7f7",graph:["#87d5fc","#efbd72","#70ddbd","#d29ecc","#a9bfdb"]},
    "Bronze": {Window:"#201e1b",WindowBorder:"#39332d",Toolbar:"#524940",FG1:"#ece4d9",
               SystemAccentColor:"#ffc387",graph:["#ffc589","#97c3ed","#a4d5a5","#dda2b7","#ccb6a0"]}
}
function shell(prefs) {
    return Object.assign({},graphite,finishes[prefs.finish || "Graphite"] || {},prefs.themeOverrides || {})
}

// Pilot lamps are separate from the printed cap.
const utility = {top:"#535964", bottom:"#30343c", edge:"#747b85", ink:"#f5f7fa"}
const command = {top:"#ece5d0", bottom:"#b6b09f", edge:"#dcd5bf", ink:"#191d21"}
const primary = {top:"#b5e1cb", bottom:"#78b5a1", edge:"#a1d3bb", ink:"#10241f"}
const danger  = {top:"#88423b", bottom:"#502724", edge:"#bd7062", ink:"#fff1e7"}
const idle    = {top:"#33373d", bottom:"#2e3137", edge:"#44484f", ink:"#a1a6ae"}

// The arrow cutouts and the corresponding history markers share a lamp.
const incoming = {ink:"#0be8c7", edge:"#001e19", even:"#112924", odd:"#17312b"}
const outgoing = {ink:"#ff7654", edge:"#380900", even:"#2c1d1c", odd:"#372421"}
