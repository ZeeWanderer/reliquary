pragma ComponentBehavior: Bound
import QtQuick
import "Actions.js" as Actions
import QtQuick.Controls.Basic as Controls

Controls.Popup {
    id: menu
    objectName: "actionMenu"
    parent: Controls.Overlay.overlay
    popupType: Controls.Popup.Item
    focus: true; modal: true; dim: false; padding: 0
    closePolicy: Controls.Popup.NoAutoClose
    width: parent.width; height: parent.height
    property Item owner
    property var panels: []
    background: Item {}
    contentItem: Item {
        id: deck
        MouseArea {
            anchors.fill: parent; acceptedButtons: Qt.AllButtons
            onPressed: menu.close()
            onWheel: event=>event.accepted=true
        }
    }
    Component { id: factory; MenuPanel {} }

    function present(source,point,title,options) {
        const entries=Actions.entries(options)
        if (!entries.length) return
        trim(0)
        owner=source
        open()
        return push(point,title,entries)
    }
    function push(origin,caption,actions,selectFirst=true) {
        const baseWidth=panels[0]?.baseWidth || (actions.some(a=>a.symbol) ? 260 : 298)
        const panel=factory.createObject(deck,{menu,depth:panels.length,origin,caption,actions,baseWidth})
        panels.push(panel)
        panel.activate(selectFirst)
        return panel
    }
    function trim(count) {
        intent.stop()
        if (panels.length<=count) return
        while (panels.length>count) {
            const old=panels.pop()
            old.visible=false
            old.destroy()
        }
        if (count) {
            panels[count-1].expanded=-1
            panels[count-1].activate()
        }
    }
    function expand(panel,index,top,keyboard) {
        intent.stop()
        if (panel.expanded===index) {
            if (keyboard) panels[panel.depth+1].activate()
            return
        }
        const children=panel.actions[index].children
        const branch=typeof children==="function" ? children() : {items:children}
        const entries=Actions.entries(branch.items)
        if (!entries.length) return
        trim(panel.depth+1)
        panel.expanded=index
        const right=panel.x+panel.width-2, left=panel.x-panel.width+2
        const child=push(Qt.point(panel.opensLeft ? left : right,top),"",entries,keyboard)
        child.preferLeft=panel.opensLeft
        if (branch.opened) branch.opened(child)
    }
    // Protect only movement aimed at the open child. Project the last
    // pointer segment onto its near edge, in either opening direction.
    function aimedAt(child,from,to) {
        const dx=to.x-from.x
        if (!dx) return false
        const edge=dx>0 ? child.x : child.x+child.width
        const distance=(edge-to.x)/dx
        if (distance<0) return false
        const y=to.y+distance*(to.y-from.y)
        return y>=child.y-5 && y<=child.y+child.height+5
    }
    function hover(panel,index,from,to) {
        const child=panels[panel.depth+1]
        if (intent.running && intent.panel===panel && intent.index===index && !child) return
        intent.stop()
        if (panel.expanded===index) return
        const crossing=child && from && aimedAt(child,from,to)
        if (!crossing) {
            if (child) trim(panel.depth+1)
            panel.highlight(index)
            if (!panel.actions[index].children) return
        }
        // Delay opening a flyout during a sweep, never ordinary row feedback.
        intent.panel=panel
        intent.index=index
        intent.interval=crossing ? 160 : 80
        intent.start()
    }
    function leave(panel) {
        if (intent.panel===panel) intent.stop()
    }
    Timer {
        id: intent
        property MenuPanel panel
        property int index
        onTriggered: {
            if (!panel?.visible) return
            if (panel.expanded>=0) {
                menu.trim(panel.depth+1)
                panel.highlight(index)
            }
            if (panel.actions[index].children) panel.choose(index)
        }
    }
    function invoke(action) {
        const valid=owner && owner.visible && owner.enabled
        close()
        if (valid) action.run()
    }
    onClosed: { trim(0); owner=null }
    onOwnerChanged: if (!owner && visible) close()
}
