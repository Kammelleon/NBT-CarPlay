# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# generate the two dials in Classic RHMI coordinates
from pathlib import Path
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
PAGE_TITLE = "Boost"
BOOST_CAPTION = "Boost (bar)"
TORQUE_CAPTION = "Torque (Nm)"
BOOST_SCALE = ["0", "0.5", "1", "1.5", "2"]
TORQUE_SCALE = ["0", "160", "320", "480", "640"]
TEXTS = [PAGE_TITLE, BOOST_CAPTION, TORQUE_CAPTION, *BOOST_SCALE, *TORQUE_SCALE[1:]]
LEFT, RIGHT = 314, 734
CY = 185
POINTS = [(-63,43),(-63,-43),(0,-81),(63,-43),(63,43)]
DIGIT_WIDTH = {"0":20,"0.5":49,"1":19,"1.5":49,"2":20,"160":59,"320":59,"480":59,"640":59}


def write(output):
    tree = ET.Element("pluginApps")
    app = ET.SubElement(tree,"pluginApp",applicationType="Multimedia",applicationWeight="200",text=PAGE_TITLE)
    ET.SubElement(app,"entryButton",id="1",action="2",model="3")
    actions=ET.SubElement(app,"actions")
    ET.SubElement(actions,"hmiAction",id="2",target="10",targetModel="5")
    models=ET.SubElement(app,"models")
    ET.SubElement(models,"textIdModel",id="3",textId="1",preinst="false")
    ET.SubElement(models,"raIntModel",id="5",value="10")
    for model in (31,33):
        ET.SubElement(models,"imageIdModel",id=str(model),imageId="55000")
    for model in (32,34):
        ET.SubElement(models,"raDataModel",id=str(model))
    text_models = {}
    for idx, text in enumerate(TEXTS[1:],2):
        text_models[text] = idx+50
        ET.SubElement(models,"textIdModel",id=str(idx+50),textId=str(idx))
    ev=ET.SubElement(app,"events")
    ET.SubElement(ev,"focusEvent",id="20",target="10")
    states=ET.SubElement(app,"hmiStates")
    state=ET.SubElement(states,"hmiState",id="10",textModel="3",text=PAGE_TITLE)
    ET.SubElement(ET.SubElement(state,"properties"),"property",id="24",value="3")
    components=ET.SubElement(state,"components")
    def widget(kind, model, x, y, w, h, text=None, enabled=True):
        attrs=dict(id=str(100+len(components)),model=str(model))
        if text is not None:
            attrs["text"]=text
        props=ET.SubElement(ET.SubElement(components,kind,**attrs),"properties")
        for key,val in ((1,"true" if enabled else "false"),(2,"false"),(3,"true"),(39,0),(9,w),(10,h),(20,x),(21,y)):
            ET.SubElement(props,"property",id=str(key),value=str(val))
    def label(model,text,cx,cy,ink_width,enabled=True):
        # Classic insets text 16 px from the left edge
        widget("label",model,cx-ink_width//2-16,cy-20,ink_width+64,42,text,enabled)
    for cx,model in ((LEFT,31),(RIGHT,33)):
        widget("image",model,cx-158,CY-158,316,316)
    for cx,scale in ((LEFT,BOOST_SCALE), (RIGHT,TORQUE_SCALE)):
        for (dx,dy),s in zip(POINTS,scale):
            label(text_models[s],s,cx+dx,CY+dy,DIGIT_WIDTH[s],enabled=False)
    label(32,"--",LEFT,CY,72)
    label(34,"--",RIGHT,CY,60)
    label(text_models[BOOST_CAPTION],BOOST_CAPTION,LEFT,CY+127,184)
    label(text_models[TORQUE_CAPTION],TORQUE_CAPTION,RIGHT,CY+127,206)
    ET.indent(tree,space="  ")
    body = ET.tostring(tree, encoding="unicode").replace(" />", "/>")
    output.write_bytes(('<?xml version="1.0" encoding="UTF-8"?>\n'+body+'\n').encode("utf-8"))


if __name__=="__main__":
    write(HERE/"BoostAndTorque.xml")
