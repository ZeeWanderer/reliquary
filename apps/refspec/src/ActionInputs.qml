pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "Commands.js" as Commands

ColumnLayout {
    id: inputs
    required property var definition
    readonly property var fields: definition.inputs || []
    signal edited(var fields)

    function modify(index,key,value) {
        const copy=fields.slice()
        copy[index]=Object.assign({},copy[index],{[key]:value})
        edited(copy)
    }
    function move(index,delta) {
        const copy=fields.slice()
        const item=copy.splice(index,1)[0]
        if (delta) copy.splice(index+delta,0,item)
        edited(copy)
    }
    RowLayout {
        Label { text: "Inputs"; font.bold: true; Layout.fillWidth: true }
        Key {
            objectName: "addInput"; text: "Add input"; symbol: "plus"
            onClicked: {
                let i=1
                while (inputs.fields.some(f=>f.name==="value"+i)) ++i
                inputs.edited(inputs.fields.concat([{type:"Text",name:"value"+i}]))
            }
        }
    }
    Repeater {
        model: inputs.fields.length
        delegate: ColumnLayout {
            id: row
            required property int index
            readonly property var spec: inputs.fields[index] || ({})
            Layout.fillWidth: true
            RowLayout {
                ChoiceKey {
                    objectName: "inputType-"+row.index; fullWidth: true; Layout.preferredWidth: 150
                    options: ["Text","Path","Checkbox","Choice","Local branch","Remote branch"]
                    value: row.spec.type || "Text"
                    onChosen: v=>inputs.modify(row.index,"type",v)
                }
                Field {
                    objectName: "inputName-"+row.index; search: false; Layout.fillWidth: true
                    placeholderText: "Input name"; text: row.spec.name || ""
                    onTextEdited: inputs.modify(row.index,"name",text)
                }
                Key { symbol: "up"; hint: "Move input up"; enabled: row.index>0; onClicked: inputs.move(row.index,-1) }
                Key { symbol: "down"; hint: "Move input down"; enabled: row.index+1<inputs.fields.length; onClicked: inputs.move(row.index,1) }
                Key { symbol: "close"; hint: "Remove input"; onClicked: inputs.move(row.index,0) }
            }
            RowLayout {
                Label { text: "{"+(row.spec.name || "")+"}"; mono: true; color: "#ffc16f" }
                Field {
                    objectName: "inputLabel-"+row.index; search: false; Layout.fillWidth: true
                    placeholderText: "Prompt"; text: row.spec.label || ""
                    onTextEdited: inputs.modify(row.index,"label",text)
                }
                Field {
                    visible: row.spec.type==="Choice"; search: false; Layout.fillWidth: true
                    placeholderText: "Choices · public|private"; text: row.spec.options || ""
                    onTextEdited: inputs.modify(row.index,"options",text)
                }
            }
        }
    }
    Label {
        Layout.fillWidth: true; visible: !!text; color: "#ffc16f"; wrapMode: Text.Wrap
        text: Commands.inputProblem(inputs.definition)
    }
}
