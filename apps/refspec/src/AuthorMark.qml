import QtQuick

// A stamped 5 × 5 author mark. No account lookup or image cache.
Canvas {
    id: mark
    required property string pattern
    implicitWidth: 19; implicitHeight: 19
    onPatternChanged: requestPaint()
    onPaint: {
        const ctx=getContext("2d")
        ctx.reset()
        const unit=Math.floor((width-4)/5)
        const side=unit*5
        const start=Math.floor((width-side)/2)
        ctx.fillStyle="#101418"
        ctx.fillRect(0,0,width,height)
        ctx.fillStyle="#dedbce"
        ctx.fillRect(1,1,width-2,height-2)
        const bits=parseInt(pattern,16)
        const colors=["#49645c","#615276","#7c493e","#355f83","#5f6638","#874763","#72562b","#306568"]
        ctx.fillStyle=colors[(bits>>16)&7]
        for (let y=0;y<5;++y)
            for (let x=0;x<5;++x)
                if (bits & (1<<(y*3+Math.abs(2-x))))
                    ctx.fillRect(start+x*unit,start+y*unit,unit,unit)
    }
}
