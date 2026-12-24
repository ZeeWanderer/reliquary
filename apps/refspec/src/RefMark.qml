import QtQuick

Canvas {
    implicitWidth: 15; implicitHeight: 15
    required property string kind
    required property color strokeColor
    onStrokeColorChanged: requestPaint()
    onKindChanged: requestPaint()
    onPaint: {
        const c=getContext("2d")
        c.reset()
        c.strokeStyle=strokeColor; c.lineWidth=1.5
        c.lineJoin="round"; c.lineCap="round"; c.beginPath()
        c.scale(width/15,height/15)
        if (kind==="worktrees") {
            c.rect(1.5,2,8.5,8); c.moveTo(5,10); c.lineTo(5,13); c.lineTo(13.5,13)
            c.lineTo(13.5,5); c.lineTo(10,5)
        } else if (kind==="submodules") {
            c.rect(1.5,1.5,12,12); c.rect(5.5,5.5,7.5,7.5)
        } else if (kind==="pins") {
            c.moveTo(6,2); c.lineTo(13,2); c.lineTo(13,9); c.lineTo(10,8); c.lineTo(7,11)
            c.lineTo(4,8); c.lineTo(7,5); c.closePath(); c.moveTo(5,10); c.lineTo(2,13)
        } else if (kind==="folder") {
            c.moveTo(1.5,3); c.lineTo(6,3); c.lineTo(7.5,5); c.lineTo(13.5,5)
            c.lineTo(13.5,12); c.lineTo(1.5,12); c.closePath()
        } else if (kind==="remote") {
            for (const y of [2,8]) { c.rect(1.5,y,12,5); c.moveTo(4,y+2.5); c.lineTo(5,y+2.5) }
        } else if (kind==="HEAD") {
            c.arc(7.5,7.5,5.2,0,Math.PI*2); c.moveTo(9,7.5); c.arc(7.5,7.5,1.5,0,Math.PI*2)
        } else if (kind==="All branches") {
            for (const y of [3,7.5,12]) { c.moveTo(2,y); c.lineTo(3,y); c.moveTo(6,y); c.lineTo(13,y) }
        } else if (kind==="current") {
            c.lineWidth=2; c.moveTo(3,7.5); c.lineTo(6,10.5); c.lineTo(12,4.5)
        } else if (kind==="remotes") {
            c.moveTo(4,11.5)
            c.bezierCurveTo(0,11.5,0,6,4,6)
            c.bezierCurveTo(5,1.5,11,2,11.5,6.5)
            c.bezierCurveTo(15,6.5,15,11.5,11.5,11.5)
            c.closePath()
        } else if (kind==="tags") {
            c.moveTo(2.5,2.5); c.lineTo(7,2.5); c.lineTo(13,8.5); c.lineTo(8.5,13)
            c.lineTo(2.5,7); c.closePath(); c.moveTo(5,5); c.lineTo(5.2,5.2)
        } else {
            c.moveTo(4,4); c.lineTo(4,11); c.quadraticCurveTo(4,8,8,8); c.quadraticCurveTo(11,8,11,4)
            for (const [x,y] of [[4,3],[4,12],[11,3]]) {
                c.moveTo(x+1.3,y); c.arc(x,y,1.3,0,Math.PI*2)
            }
        }
        c.stroke()
    }
}
