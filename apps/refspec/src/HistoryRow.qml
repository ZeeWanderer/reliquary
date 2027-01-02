pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import "Materials.js" as Materials

Rectangle {
    id: row
    required property var history
    required property int index
    required property var entry
    readonly property var browser: history.browser
    readonly property string oid: entry.id || ""
    readonly property bool head: !!oid && oid===browser.head
    readonly property bool merge: (entry.parents?.length || 0)>1
    readonly property bool chosen: index===browser.selected
    readonly property bool base: !!oid && oid===browser.comparisonBase
    readonly property var refs: history.badges[oid] || []
    readonly property string stateName: entry.status || ""
    readonly property var skin: Window.window?.skin
    readonly property var paletteInks: skin?.graph || Materials.graphite.graph
    readonly property int lane: entry.column ?? 0
    readonly property bool hasPath: (entry.pathId ?? -1)>=0 && lane<entry.tracks
    readonly property color pathInk: paletteInks[(entry.ink ?? 0)%paletteInks.length]
    readonly property bool leader: hasPath && labels.visible
    readonly property int dotX: 19+lane*history.laneSpacing
    readonly property bool tracing: hasPath && (overDot.hovered || overLeader.hovered || overRefs.hovered)
    onTracingChanged: {
        if (tracing) history.traceOwner=row
        else if (history.traceOwner===row) history.traceOwner=null
    }
    readonly property var direction: stateName==="incoming" ? skin?.incoming :
                                     stateName==="outgoing" ? skin?.outgoing : null
    readonly property string marker: direction ? direction.marker : ""
    readonly property color ink: direction ? direction.ink : Materials.remote.ink
    readonly property string description: [
        head ? "HEAD · "+browser.branch : "", merge ? "Merge · "+entry.parents.length+" parents" : "",
        stateName==="incoming" ? "On "+browser.upstream+", missing from HEAD" :
        stateName==="outgoing" ? "On HEAD, missing from "+browser.upstream :
        stateName==="remote" ? "Remote only · outside local branches" : "",
        entry.fileAtCommit, history.tags[oid], [entry.author,entry.date].filter(Boolean).join("   ·   "), oid
    ].filter(Boolean).join("\n")
    objectName: "revision-"+index
    Accessible.role: Accessible.ListItem
    Accessible.name: (entry.subject || "")+" "+description
    readonly property bool inRange: history.includes(index)
    Accessible.selected: chosen || base || inRange
    color: chosen || inRange ? "#473a29" : base ? "#303c4f" : hover.hovered ? "#293236" :
           head ? "#1b302a" : direction ? (index%2 ? direction.odd : direction.even) :
           index%2 ? "#171d1d" : "#101515"
    Rectangle {
        visible: row.head || !!row.stateName || row.base
        width: 3; height: row.height
        color: row.head ? Materials.checkout.ring : row.base ? "#a7baf1" : row.ink
    }
    HoverHandler { id: hover }
    Tip { shown: hover.hovered && !!row.oid && !row.tracing; text: row.entry.subject || "(no subject)"; detail: row.description }
    T.ContextMenu.onRequested: p=>row.history.menu(row,p,row.entry,row.index)
    MouseArea {
        anchors.fill: parent
        onClicked: event=>{ if (row.oid) row.history.pick(row.index,!!(event.modifiers & Qt.ControlModifier),!!(event.modifiers & Qt.ShiftModifier)) }
    }
    Item {
        x: row.dotX-width/2; y: (row.height-height)/2
        width: row.history.laneSpacing; height: 20; visible: row.hasPath
        HoverHandler { id: overDot }
    }
    Item {
        visible: row.leader
        x: row.dotX; y: (row.height-height)/2
        width: Math.max(0,row.history.graph-x); height: 8
        HoverHandler { id: overLeader }
    }
    Canvas {
        objectName: "historyGraph-"+row.index
        width: row.history.graph; height: row.height
        property var dataRow: row.entry
        property bool current: row.head
        readonly property var skin: row.skin
        readonly property int step: row.history.laneSpacing
        readonly property int trace: row.history.tracedPath
        readonly property bool leader: row.leader
        onLeaderChanged: requestPaint()
        onSkinChanged: requestPaint()
        onStepChanged: requestPaint()
        onTraceChanged: requestPaint()
        onDataRowChanged: requestPaint()
        onCurrentChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const c=getContext("2d")
            c.reset()
            if (!dataRow.id) return
            const mid=height/2
            const colors=row.paletteInks
            const pen=skin?.pen || 1.7
            function pos(n) { return 19+n*step }
            const edges=dataRow.edges || []
            function shape(edge) {
                c.moveTo(pos(edge.from),edge.upper ? 0 : mid)
                if (edge.from===edge.to) c.lineTo(pos(edge.to),edge.upper ? mid : height)
                else {
                    const bend=edge.upper ? mid/2 : mid*1.5
                    c.bezierCurveTo(pos(edge.from),bend,pos(edge.to),bend,pos(edge.to),edge.upper ? mid : height)
                }
            }
            function segment(edge) {
                c.beginPath()
                shape(edge)
                c.strokeStyle=colors[edge.ink%colors.length]
                c.globalAlpha=trace<0 || trace===edge.pathId ? 1 : 0.34
                c.lineWidth=pen+(trace===edge.pathId ? 1 : 0)
                c.stroke()
            }
            for (const edge of edges) if (edge.from===edge.to && edge.pathId!==trace) segment(edge)
            // Break the straight rails behind crossings. Cut all gaps
            // before drawing bends so adjacent parents never erase each other.
            if (trace<0 && edges.some(e=>Math.abs(e.from-e.to)>1)) {
                c.beginPath()
                for (const edge of edges) if (Math.abs(edge.from-edge.to)>1) shape(edge)
                c.save()
                c.globalCompositeOperation="destination-out"
                c.lineWidth=pen+3
                c.stroke()
                c.restore()
            }
            for (const edge of edges) if (edge.from!==edge.to && edge.pathId!==trace) segment(edge)
            if (trace>=0) for (const edge of edges) if (edge.pathId===trace) segment(edge)
            c.globalAlpha=1
            const column=row.lane
            if (column>=dataRow.tracks) { c.fillStyle="#dedede"; c.fillText("…",width-12,mid+2); return }
            const x=row.dotX
            // A single dotted guide identifies the whole group of refs.
            // Keep the dots clear of the commit ring and solid graph rails.
            if (leader) {
                c.fillStyle=row.pathInk
                c.globalAlpha=trace===dataRow.pathId ? 1 : trace<0 ? 0.55 : 0.16
                const start=x+(current || row.merge ? 9 : 7)
                const pitch=step/Math.max(2,Math.round(step/5))
                for (let p=x+pitch/2;p<width-3;p+=pitch)
                    if (p>=start) c.fillRect(Math.round(p)-1,mid-1,2,2)
            }
            const active=trace>=0 && (trace===dataRow.pathId || edges.some(e=>e.pathId===trace &&
                (e.upper ? e.to : e.from)===column))
            c.globalAlpha=trace<0 || active || current ? 1 : 0.48
            c.strokeStyle=row.pathInk
            c.lineWidth=pen+(active ? 0.7 : 0)
            c.fillStyle="#101515"
            c.beginPath()
            c.arc(x,mid,current ? 6.5 : row.merge ? 5.5 : 3.5,0,Math.PI*2)
            c.fill(); c.stroke()
            if (current) c.strokeStyle=Materials.checkout.ring
            if (dataRow.parents.length>1) {
                c.beginPath(); c.moveTo(x-3,mid); c.lineTo(x+3,mid); c.moveTo(x,mid-3); c.lineTo(x,mid+3); c.stroke()
            } else if (current) {
                c.fillStyle=Materials.checkout.ring; c.beginPath(); c.arc(x,mid,3,0,Math.PI*2); c.fill()
            }
        }
    }
    component Badge: Rectangle {
        property alias text: title.text
        property alias ink: title.color
        radius: 3
        Layout.preferredWidth: title.implicitWidth+12; Layout.preferredHeight: 19
        Layout.rightMargin: 6
        Label {
            id: title
            anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
            font.weight: Font.Black; font.pixelSize: 12
        }
    }
    RowLayout {
        x: row.history.graph; width: row.width-x-row.history.columnInset; height: row.height; spacing: 0
        Badge { visible: row.head && row.history.width<=510; text: "HEAD"; ink: Materials.checkout.ink; color: Materials.checkout.face }
        Badge { visible: row.base; text: "BASE"; ink: "#c5d5ff"; color: "#374d6e" }
        Label {
            visible: !!row.marker; text: row.marker; color: row.ink; font.pixelSize: 16
            font.weight: Font.Black; horizontalAlignment: Text.AlignHCenter
            Layout.preferredWidth: 16; Layout.rightMargin: 5
        }
        Row {
            id: labels
            HoverHandler { id: overRefs }
            visible: !!row.refs.length && row.history.width>510
            readonly property int limit: row.history.width>1040 ? 2 : 1
            readonly property int budget: Math.min(360,Math.round(row.history.width*0.23))
            spacing: 4; Layout.rightMargin: 8
            Repeater {
                model: row.refs.slice(0,labels.limit)
                RefBadge {
                    required property var modelData
                    id: refChip
                    ref: modelData
                    Tip {
                        shown: row.tracing && refChip.hovered && (refChip.shortened || refChip.overRemote)
                        text: refChip.overRemote ? refChip.ref.upstream?.name || "" : refChip.ref.name
                        detail: refChip.overRemote ? "" : refChip.ref.upstream?.name || ""
                    }
                    T.ContextMenu.onRequested: p=>row.history.badgeMenu(refChip,p,refChip.refAt(p.x))
                    limit: Math.max(68,Math.floor((labels.budget-extra.width-8)/Math.max(1,Math.min(labels.limit,row.refs.length))))
                }
            }
            Label {
                id: extra
                objectName: "moreRefs-"+row.index
                HoverHandler { id: extraHover; blocking: false }
                Tip {
                    shown: row.tracing && extraHover.hovered && !!extra.text
                    text: "More references"
                    detail: shown ? row.refs.slice(labels.limit).map(r=>r.upstream ? r.name+" · "+r.upstream.name : r.name).join("\n") : ""
                }
                height: 19; font.pixelSize: 12
                text: row.refs.length>labels.limit ? "+"+(row.refs.length-labels.limit) : ""
            }
        }
        Label {
            Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.rightMargin: 10
            text: row.oid ? row.entry.subject || "(no subject)" : "…"
            color: row.chosen ? "#ffbc58" : row.head ? "#b2f5db" : "#d6dadd"
            font.bold: row.chosen || row.head
        }
        Label {
            Layout.preferredWidth: row.history.hashes; visible: row.history.hashes>0
            text: row.oid.slice(0,9); font.pixelSize: 12; mono: true; color: "#9fb6c4"
        }
        Label {
            Layout.preferredWidth: row.history.authors; visible: row.history.authors>0
            leftPadding: mark.active ? 24 : 0
            Loader {
                id: mark
                objectName: "historyMark-"+row.index
                active: row.history.marks && row.history.authors>0 && !!row.entry.authorMark
                anchors.verticalCenter: parent.verticalCenter
                sourceComponent: AuthorMark { pattern: row.entry.authorMark || "" }
            }
            text: row.entry.author || ""; font.pixelSize: 13; color: "#b8c1cb"; rightPadding: 10
        }
        Label {
            objectName: "historyDate-"+row.index
            Layout.preferredWidth: row.history.dates; visible: row.history.dates>0
            text: {
                const prefs=row.browser.workspace.prefs
                if (!row.entry.seconds) return (row.entry.date || "").slice(0,10)
                const when=new Date(row.entry.seconds*1000)
                if (prefs.timeStyle==="Regional")
                    return when.toLocaleDateString(Qt.locale(prefs.region || Qt.locale().name),Locale.ShortFormat)
                if (prefs.timeStyle==="Date and time")
                    return Qt.formatDateTime(when,prefs.clock12 ? "yyyy-MM-dd h:mm AP" : "yyyy-MM-dd hh:mm")
                if (prefs.timeStyle==="Relative") {
                    const minutes=Math.floor((Date.now()-when.getTime())/60000)
                    if (minutes>=0) return minutes<1 ? "Now" : minutes<60 ? minutes+" min ago" :
                        minutes<1440 ? Math.floor(minutes/60)+" h ago" : Math.floor(minutes/1440)+" d ago"
                }
                return row.entry.date.slice(0,10)
            }
            font.pixelSize: 12; color: "#a7b2bb"
        }
    }
}
