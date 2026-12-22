static void icon(
    HDC dc,int id,int x,int y,
    int size,COLORREF color
) {
    using namespace Gdiplus;

    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);

    float s = size/24.0f;

    Pen pen(
        Color(255,GetRValue(color),
        GetGValue(color),GetBValue(color)),
        s*1.9f
    );

    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);

    switch(id) {
case 0: {
{ PointF points[] = {
PointF(x+s*8,y+s*5),
PointF(x+s*8,y+s*19),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*16,y+s*5),
PointF(x+s*16,y+s*19),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
case 1: {
{ PointF points[] = {
PointF(x+s*7,y+s*4),
PointF(x+s*20,y+s*12),
PointF(x+s*7,y+s*20),
PointF(x+s*7,y+s*4),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
case 2: {
{ PointF points[] = {
PointF(x+s*5,y+s*5),
PointF(x+s*19,y+s*19),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*19,y+s*5),
PointF(x+s*5,y+s*19),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
case 3: {
{ PointF points[] = {
PointF(x+s*13,y+s*3),
PointF(x+s*21,y+s*3),
PointF(x+s*21,y+s*11),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*21,y+s*3),
PointF(x+s*10,y+s*14),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*10,y+s*4),
PointF(x+s*4,y+s*4),
PointF(x+s*4,y+s*20),
PointF(x+s*20,y+s*20),
PointF(x+s*20,y+s*14),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
case 4: {
{ PointF points[] = {
PointF(x+s*2,y+s*4),
PointF(x+s*10,y+s*4),
PointF(x+s*13,y+s*7),
PointF(x+s*22,y+s*7),
PointF(x+s*22,y+s*20),
PointF(x+s*2,y+s*20),
PointF(x+s*2,y+s*4),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*2,y+s*10),
PointF(x+s*22,y+s*10),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
case 5: {
{ PointF points[] = {
PointF(x+s*12,y+s*3),
PointF(x+s*12,y+s*15),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*7,y+s*10),
PointF(x+s*12,y+s*15),
PointF(x+s*17,y+s*10),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*4,y+s*16),
PointF(x+s*4,y+s*21),
PointF(x+s*20,y+s*21),
PointF(x+s*20,y+s*16),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
case 6: {
{ PointF points[] = {
PointF(x+s*12,y+s*2),
PointF(x+s*17,y+s*3),
PointF(x+s*21,y+s*7),
PointF(x+s*22,y+s*12),
PointF(x+s*21,y+s*17),
PointF(x+s*17,y+s*21),
PointF(x+s*12,y+s*22),
PointF(x+s*7,y+s*21),
PointF(x+s*3,y+s*17),
PointF(x+s*2,y+s*12),
PointF(x+s*3,y+s*7),
PointF(x+s*7,y+s*3),
PointF(x+s*12,y+s*2),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*7,y+s*12),
PointF(x+s*10,y+s*15),
PointF(x+s*17,y+s*8),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
case 7: {
{ PointF points[] = {
PointF(x+s*12,y+s*3),
PointF(x+s*22,y+s*21),
PointF(x+s*2,y+s*21),
PointF(x+s*12,y+s*3),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*12,y+s*9),
PointF(x+s*12,y+s*14),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
{ PointF points[] = {
PointF(x+s*12,y+s*17),
PointF(x+s*12,y+s*18),
}; g.DrawLines(&pen,points,int(sizeof(points)/sizeof(points[0]))); }
break; }
} }
