.pragma library
// Upper stock, face, pressed edge, tab ink, trim.
var paper = [
    {name:"Manila",top:"#edc47c",face:"#e2b566",edge:"#b98946",ink:"#633b1e",trim:"#90642d"},
    {name:"Primrose",top:"#fff1bd",face:"#f5de9e",edge:"#d2b571",ink:"#674d24",trim:"#a68b4e"},
    {name:"Sage",top:"#deebce",face:"#bbd6af",edge:"#93af83",ink:"#31563f",trim:"#668465"},
    {name:"Sky",top:"#dceaf4",face:"#bad4e6",edge:"#8facbf",ink:"#314f65",trim:"#597c94"}
]

function index(name) { return Math.max(0,paper.findIndex(p => p.name===name)) }
