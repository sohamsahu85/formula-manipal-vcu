#!/usr/bin/env python3
"""
make_workbook.py - write an i2 workbook (.i2wkb) that plots the channels
log2motec.py produces for the can_data* inverter/BMS/IMU logs.

Structure copied from an i2 Default.i2wkb: Workbook > Worksheet > Time/Distance
control > Graph groups > Traces. Trace Id is the channel name, so this only works
with .ld files from log2motec.py. Edit PANELS to change what is shown.

Usage: python make_workbook.py [out.i2wkb]
Then in i2: open the .ld first, then open this workbook from the Workbook menu.
"""
import sys
from xml.sax.saxutils import quoteattr

PANELS = [  # one stacked graph each; weight = relative height
    (2, ["Motor_Speed"]),
    (2, ["Commanded_Torque", "Torque_Feedback"]),
    (2, ["DC_Bus_Voltage", "BMS_TotalV"]),
    (2, ["DC_Bus_Current", "BMS_Current"]),
    (2, ["Phase_A_Current", "Phase_B_Current", "Phase_C_Current"]),
    (2, ["Module_A_Temp", "Module_B_Temp", "Module_C_Temp", "Gate_Driver_Temp", "RTD1_Temp", "RTD2_Temp"]),
    (1, ["Log_Valid"]),
]

GRAPH = """      <Graph Name="Group {n}" ScaleMode="2" ScaleMin="0" ScaleMax="1">
       <Edges Mode="0" TopEdge="{top}" BottomEdge="{bot}"/>
       <Edges Mode="1" TopEdge="0" BottomEdge="1000"/>
       <Lines>
        <Line Index="0" Enabled="1" Value="0" Color="210,210,210"/>
        <Line Index="1" Enabled="0" Value="0" Color="0,0,248"/>
        <Line Index="2" Enabled="0" Value="0" Color="248,0,0"/>
       </Lines>
       <Traces ActiveTrace={active}>
{traces}
       </Traces>
      </Graph>"""

TD_ATTRS = ('ShowCaption="0" AutoCaption="0" LinkZoom="1" ModeId="0" ShowDataLegend="1" '
            'ShowColorLegend="1" TraceLineWidth="1" TracePointSize="3" TraceStyle="0" LinkCursor="1" '
            'LinkDatum="1" ShowKeyValues="1" ShowKeyStats="1" KeyMode="0" KeyPos="1" ShowGridLines="1" '
            'ShowXAxis="1" ShowXAxisScrollBar="0" ShowYAxis="1" ShowYAxisScrollBar="1" ShowMarkers="1" '
            'ShowVSP="0" ShowDeviveEvents="1" ShowBands="1" TOD.Show="1" TOD.Format.Time="%X" '
            'TOD.Format.Date="%d %b %Y" TOD.UTC="UTC Time" TOD.Offset.Type="0" TOD.Offset.Mins="0" '
            'TOD.TZ.Show="0" BandGroup="Outings:Laps:Track Sections:Default" BandMode="1" '
            'OverlapMode="0" VariancePos="0.25" VarianceAutoScale="1"')


def build():
    total = sum(w for w, _ in PANELS)
    graphs, top, acc = [], 0, 0
    for n, (w, chans) in enumerate(PANELS, 1):
        acc += w
        bot = round(1000 * acc / total)
        traces = "\n".join('        <Trace Id=%s DisplayUnit="" DisplayDPS="0" Visible="1"/>'
                           % quoteattr(c) for c in chans)
        graphs.append(GRAPH.format(n=n, top=top, bot=bot, active=quoteattr(chans[0]), traces=traces))
        top = bot
    return ('<?xml version="1.0"?>\n'
            '<Workbook Locale="English_India.1252" DefaultLocale="C" Version="200" Name="CAN Data" '
            'Profile="Circuit" Active="Worksheets">\n'
            ' <Worksheets Version="100" Name="Worksheets" PosPC="0,0,1000,1000" Active="CAN Data">\n'
            '  <Worksheet Version="200" Name="CAN Data" LinkTo="Laps" LockByGPSTime="0">\n'
            '   <Controls Active="Time/Distance [1]">\n'
            '    <MoTeC.TimeDistance Version="100" Name="Time/Distance [1]" PosPC="0,0,1000,1000" %s>\n'
            '     <Graphs ActivateChild="Group 1">\n%s\n     </Graphs>\n'
            '     <Cursor Version="1" Style="1" Snap="1"/>\n'
            '    </MoTeC.TimeDistance>\n'
            '   </Controls>\n  </Worksheet>\n </Worksheets>\n</Workbook>\n') % (TD_ATTRS, "\n".join(graphs))


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "CAN_Data.i2wkb"
    open(out, "w", newline="\n").write(build())
    print("wrote", out)
