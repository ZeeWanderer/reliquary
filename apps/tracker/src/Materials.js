.pragma library
.import "Stocks.js" as Stocks

// Columns are Classic, Lamplight and Carbon. Each entry names the surface
// and its role. Independent finishes leave fixed hardware and artwork alone.
const definitions = {
    metal: {
        crown: ["#365f58", "#354946", "#434953"],
        enamel: ["#244740", "#1d302e", "#2a3038"],
        lower: ["#233f3b", "#182a28", "#21252d"],
        bevel: ["#355752", "#263d39", "#363d46"],
        outline: ["#102b28", "#0d1818", "#101319"],
        depth: ["#0c211e", "#101c1a", "#0a0e12"],
        rim: ["#789089", "#59736d", "#667282"],
        lip: ["#47625b", "#384e48", "#4b535d"],
        glint: ["#749089", "#63716b", "#778392"],
        recess: ["#122d29", "#101c1a", "#16191f"],
        railTop: ["#57716b", "#455a55", "#535c65"],
        rail: ["#304d46", "#283d39", "#323941"],
        railBottom: ["#213e39", "#1c2e2b", "#242a30"],
        railEdge: ["#3e5f57", "#30453f", "#404650"],
        railShade: ["#2a4742", "#263e38", "#30373e"],
        railFoot: ["#152d28", "#111f1c", "#171e22"],
        slot: ["#172722", "#101b19", "#0d1115"],
        slotEdge: ["#63796d", "#465b52", "#5c656c"],
        railOutline: ["#112928", "#0c1b19", "#131618"],
        search: ["#162e2c", "#10201e", "#171d21"],
        searchEdge: ["#55736a", "#4c605b", "#606c77"],
        keyTop: ["#52716a", "#475955", "#59636b"],
        key: ["#3b5d57", "#324843", "#404752"],
        keyBottom: ["#25423f", "#213530", "#292d36"],
        seat: ["#152c29", "#11201c", "#14171c"],
        controls: ["#122925", "#0f201d", "#15191f"],
        controlsEdge: ["#536f68", "#485951", "#57616a"],
        seam: ["#758a80", "#576760", "#747e88"],
        stain: ["#00000000", "#7333190d", "#97201411"],
    },
    paper: {
        sheet: ["#fbf1d7", "#d2bb92", "#29333d"],
        rim: ["#cfb88c", "#987348", "#686b6c"],
        stack: ["#e6d4b2", "#b59968", "#48505a"],
        stackEdge: ["#d4bf93", "#987a52", "#192029"],
        member: ["#fbf2da", "#d7c29c", "#303a44"],
        memberHover: ["#fff4d7", "#e0cda8", "#384651"],
        memberPicked: ["#ffe7a6", "#f0c17b", "#51504a"],
        cardTop: ["#fff9e9", "#e5d2ae", "#454e56"],
        card: ["#f7efd9", "#d3bf9a", "#313a43"],
        cardFoot: ["#eee4cc", "#c9b48e", "#2b343c"],
        cardEdge: ["#b7a990", "#876f51", "#171c22"],
        cardHover: ["#fff9e2", "#e4d1aa", "#414a53"],
        hoverFoot: ["#fff2d3", "#dfc89b", "#3b4751"],
        pickedTop: ["#fff5cf", "#f6d9a0", "#625f51"],
        picked: ["#ffeab8", "#f5ca85", "#555248"],
        pickedFoot: ["#f6d991", "#e6ae61", "#4d493e"],
        filter: ["#faecc8", "#d2bb93", "#36414b"],
        filterEdge: ["#b59f78", "#96754a", "#5b6367"],
        tabHover: ["#ebd7b0", "#bba077", "#414b55"],
        tab: ["#d1bb92", "#ac946f", "#282e33"],
        tabEdge: ["#765438", "#714e33", "#12171c"],
        counter: ["#f5e7c2", "#d6be8d", "#222a32"],
        page: ["#fbf0d4", "#d3bc96", "#29333d"],
        divider: ["#dfcdab", "#b39a72", "#242a30"],
        dividerEdge: ["#a2875d", "#876746", "#525a61"],
        pageRim: ["#b7986b", "#a58056", "#52606b"],
        pageEdge: ["#c4a36d", "#997444", "#151b20"],
        folderLabel: ["#fff2cf", "#e6c994", "#303942"],
        notice: ["#f8edce", "#d4bf99", "#303942"],
        menu: ["#fcf1d3", "#d5c09e", "#323b42"],
        back: ["#e5d9bb", "#9a7a58", "#171e25"],
        middle: ["#faf4e1", "#b79e76", "#3a434a"],
        front: ["#fff5dc", "#d6c09b", "#424e59"],
        hintTop: ["#fffbeb", "#e8d5af", "#45515d"],
        hint: ["#f9e8be", "#dac198", "#313a43"],
        hintBase: ["#dec38d", "#c6aa7b", "#1d262e"],
        underSheet: ["#e4cca0", "#b59968", "#48505a"],
        sheetEdge: ["#c7ae7f", "#987a52", "#192029"],
        menuEdge: ["#cfb88b", "#987348", "#48505a"],
    },
    printing: {
        body: ["#332f26", "#251f19", "#eee8d7"],
        ink: ["#302b20", "#251e18", "#f7efdc"],
        caption: ["#67593f", "#503c23", "#cfb893"],
        detail: ["#716448", "#4c3c2a", "#cfc4ad"],
        note: ["#67593f", "#503c23", "#d5c5a3"],
        placeholder: ["#685637", "#50391f", "#c7bda9"],
        author: ["#5c513f", "#403223", "#ccc6b2"],
        latest: ["#635639", "#43311f", "#e1d3b8"],
        progress: ["#66543a", "#534129", "#ded0b5"],
        folderNote: ["#5a4c34", "#51412a", "#d2c5ab"],
        filter: ["#504633", "#402f20", "#e3ddcd"],
        pickedTab: ["#193a35", "#162e26", "#f8efd8"],
        tab: ["#493b2c", "#291e14", "#d4cab2"],
        pickedCount: ["#35584e", "#263a30", "#e5d8be"],
        count: ["#645038", "#402b1c", "#bdb39f"],
        handwriting: ["#245671", "#163f54", "#96d1f4"],
        notes: ["#244f67", "#153c50", "#9cd3f0"],
        position: ["#254f63", "#183e53", "#9cd3f0"],
        status: ["#2d715b", "#1b533f", "#91ddbd"],
        number: ["#974029", "#69230e", "#ffb191"],
        active: ["#377158", "#20523e", "#85c6a5"],
        paused: ["#946220", "#764310", "#efb25c"],
        planned: ["#706d65", "#574f44", "#adaaa3"],
        completed: ["#3c697c", "#25536a", "#89c8e4"],
        dropped: ["#a04536", "#772820", "#fb9682"],
        rule: ["#8199a6", "#797464", "#71828d"],
        line: ["#858199a6", "#85797464", "#85788697"],
        ruling: ["#64779199", "#8274644a", "#895d7588"],
        check: ["#806e4c", "#735434", "#adaa9a"],
        tick: ["#235571", "#235571", "#9bd8f6"],
        checkLabel: ["#374d45", "#374d45", "#d4decc"],
        symbol: ["#214e62", "#214e62", "#97caf0"],
        positive: ["#305e52", "#204238", "#99d9bf"],
        heading: ["#345c65", "#1c414b", "#b5dded"],
        focus: ["#1a5261", "#1a5261", "#a0d4ff"],
        chosen: ["#1b5356", "#1b5356", "#a0dcc2"],
        menu: ["#243e38", "#243e38", "#e6ded2"],
        menuSymbol: ["#26566a", "#26566a", "#8abacf"],
        secondary: ["#605037", "#42301c", "#e6d5b8"],
        section: ["#714322", "#56351b", "#ddbd9d"],
        annotation: ["#69533a", "#483219", "#d9c7aa"],
        alert: ["#963820", "#68230e", "#ffb399"],
        linkGreen: ["#285e59", "#184635", "#92dac5"],
        linkBlue: ["#31567a", "#133650", "#9ac7f3"],
        imdb: ["#864209", "#693005", "#ffd494"],
        tmdb: ["#095d52", "#06433a", "#96ddce"],
        anilist: ["#214875", "#163653", "#a6d3ff"],
    },
    marks: {
        action: ["#25584c", "#143f35", "#9ddfc8"],
        hover: ["#155e50", "#0f302b", "#c0ffdf"],
        pressed: ["#113a33", "#082c22", "#ddffed"],
        impression: ["#38235a4c", "#2a235a4c", "#33257663"],
        wash: ["#16235a4c", "#16235a4c", "#247dc9b0"],
        focus: ["#9d482c", "#651f0e", "#ffbf82"],
        inner: ["#ac25584c", "#ac143f35", "#ba9ddfc8"],
        selected: ["#2c544d", "#2c544d", "#bcd9c6"],
        selectedText: ["#fcf1d1", "#fcf1d1", "#1a332e"],
        all: ["#306359", "#306359", "#8dcfb5"],
        filterHover: ["#190b2f28", "#190b2f28", "#3276d3be"],
        checkFill: ["#35ffffff", "#35ffffff", "#10ffffff"],
        checkHover: ["#25a58246", "#25a58246", "#4cc29052"],
        highlight: ["#30ddab46", "#30ddab46", "#1bcaa863"],
        ledgerHover: ["#12265653", "#12265653", "#1673bfb0"],
        rule: ["#99ab4733", "#99ab4733", "#a5e5896e"],
        faint: ["#77ab4733", "#77ab4733", "#99e5896e"],
        margin: ["#54b7473a", "#54b7473a", "#82e68267"],
        marginEdge: ["#43b7473a", "#43b7473a", "#71e68267"],
        marginLeft: ["#66ac573f", "#66ac573f", "#86dd775f"],
        marginRight: ["#44ac573f", "#44ac573f", "#73de755c"],
        row: ["#33245666", "#33245666", "#55758a98"],
        member: ["#3025525d", "#3025525d", "#477f9399"],
        memberLeft: ["#75b4573c", "#75b4573c", "#8bdf836c"],
        memberRight: ["#53b4573c", "#53b4573c", "#74df836c"],
        footer: ["#95ab4733", "#95ab4733", "#a5e5896e"],
        divider: ["#73849a90", "#73849a90", "#938ba3bc"],
        novel: ["#3b745d", "#3b745d", "#8bd4a9"],
        anime: ["#b34a31", "#993518", "#f49372"],
        movie: ["#80517b", "#80517b", "#d4a3e2"],
        series: ["#306480", "#306480", "#8dc3f3"],
        manga: ["#966318", "#966318", "#efbf69"],
        other: ["#4b392b", "#4b392b", "#cab58e"],
    },
    stock: {
        manilaTop: ["#edc47c", "#d0a463", "#cca060"],
        manilaFace: ["#e2b566", "#bd8c4c", "#b38954"],
        manilaEdge: ["#b98946", "#986337", "#805932"],
        manilaInk: ["#633b1e", "#3b200f", "#27170a"],
        manilaTrim: ["#90642d", "#78502e", "#604526"],
        counter: ["#254e51", "#203725", "#162f31"],
    },
}

const names = ["classic", "lamplight", "carbon"]
const labels = ["Classic", "Lamplight", "Carbon"]

// Only compiled definitions are cached. Windows own their effective choice.
const builtins = []
function builtin(id) {
    const column = names.indexOf(id)
    if (column<0) return null
    if (builtins[column]) return builtins[column]
    const result = {source:id, name:labels[column], base:id}
    for (const family of Object.keys(definitions)) {
        const surface = {}
        for (const [role,values] of Object.entries(definitions[family]))
            surface[role] = Qt.color(values[column])
        result[family] = surface
    }
    result.paper.grain = [1,0.83,0.53][column]
    result.paper.wear = [1,0.45,0.1][column]
    const stock = result.stock
    stock.folders = Stocks.paper.slice()
    stock.folders[0] = Object.freeze({name:"Manila", top:stock.manilaTop, face:stock.manilaFace,
                                     edge:stock.manilaEdge, ink:stock.manilaInk, trim:stock.manilaTrim})
    Object.freeze(stock.folders)
    for (const family of Object.keys(definitions)) Object.freeze(result[family])
    builtins[column] = Object.freeze(result)
    return builtins[column]
}

// A custom file can override only the registered inputs. Preserve the
// identity of every unaffected group when deriving its dependent states.
function resolve(data, checks) {
    if (data.error) return data
    const base = builtin(data.base)
    if (!base) return {error:"Unknown finish."}
    const v=data.overrides
    if (!v) return base
    const result=Object.assign({},base,{source:data.source,name:data.name})
    if (v["sheet.paper"] || v["paper.grain"]!==undefined) {
        const paper=Object.assign({},base.paper)
        if (v["sheet.paper"]) paper.sheet=Qt.color(v["sheet.paper"])
        paper.grain=v["paper.grain"] ?? paper.grain
        result.paper=Object.freeze(paper)
    }
    if (v["sheet.ink"] || v["sheet.handwriting"]) {
        const ink=Object.assign({},base.printing)
        if (v["sheet.ink"]) ink.body=ink.ink=Qt.color(v["sheet.ink"])
        if (v["sheet.handwriting"]) ink.notes=ink.handwriting=Qt.color(v["sheet.handwriting"])
        result.printing=Object.freeze(ink)
    }
    if (v["cabinet.enamel"]) {
        const enamel=Qt.color(v["cabinet.enamel"])
        result.metal=Object.freeze(Object.assign({},base.metal,{
            enamel, crown:Qt.lighter(enamel,1.32), lower:Qt.darker(enamel,1.08),
            bevel:Qt.lighter(enamel,1.22), rim:Qt.tint(enamel,"#55ffffff")
        }))
    }
    if (v["sheet.action"]) {
        const action=Qt.color(v["sheet.action"])
        const end=data.base==="carbon" ? "white" : "black"
        result.marks=Object.freeze(Object.assign({},base.marks,{
            action, hover:Qt.tint(action,Qt.alpha(end,0.18)),
            pressed:Qt.tint(action,Qt.alpha(end,0.36)), inner:Qt.alpha(action,0.72)
        }))
    }
    const error=validate(result,checks)
    return error ? {error} : Object.freeze(result)
}

function validate(f,checks) {
    const p=f.paper, text=f.printing, m=f.marks
    function low(ink,support,ratio=4.5) { return checks.contrast(ink,support,"black")<ratio }
    for (const key of ["enamel","crown","lower","bevel"])
        if (low("#ffebc2",f.metal[key])) return "Cabinet lettering needs darker enamel."
    for (const key of ["body","ink","handwriting","notes","status","placeholder","heading","detail",
                       "caption","number","section","annotation","alert","positive","secondary",
                       "imdb","tmdb","anilist","linkBlue","linkGreen","checkLabel"])
        if (low(text[key],p.sheet)) return key+" on sheet needs 4.5∶1."
    for (const key of ["sheet","page","filter","member","memberPicked","memberHover","notice",
                       "card","cardFoot","cardHover","hoverFoot","picked","pickedFoot"]) {
        const support=p[key]
        if (low(text.body,support)) return "Ink on "+key+" needs 4.5∶1."
        for (const state of ["action","hover","pressed"]) {
            const face=state==="action" ? support : Qt.tint(support,state==="hover" ? m.wash : m.impression)
            if (low(m[state],face)) return state+" on "+key+" needs 4.5∶1."
            if (low(m.focus,face,3)) return "Focus on "+key+" needs 3∶1."
        }
    }
    for (const face of [Qt.tint(p.sheet,m.highlight),Qt.tint(p.sheet,m.ledgerHover)]) {
        for (const key of ["ink","positive","alert","annotation"])
            if (low(text[key],face)) return key+" on folder row needs 4.5∶1."
    }
    for (const stock of f.stock.folders)
        if (low(stock.ink,stock.top) || low(stock.ink,stock.face)) return stock.name+" tab ink needs 4.5∶1."
    return ""
}
