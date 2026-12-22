static void vaultIcon(
    HDC dc,int id,int x,int y,
    int size,COLORREF tint
) {
    using namespace Gdiplus;

    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);

    float s = size/24.0f;

    Pen pen(
        Color(
            255,GetRValue(tint),
            GetGValue(tint),GetBValue(tint)
        ),
        s*1.8f
    );

    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);

    switch(id) {
case 0: {
{ PointF pts[] = {
PointF(x+s*14,y+s*9),
PointF(x+s*13,y+s*6),
PointF(x+s*10,y+s*4),
PointF(x+s*6,y+s*4),
PointF(x+s*3,y+s*7),
PointF(x+s*3,y+s*11),
PointF(x+s*6,y+s*14),
PointF(x+s*10,y+s*14),
PointF(x+s*13,y+s*12),
PointF(x+s*14,y+s*9),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*12,y+s*13),
PointF(x+s*20,y+s*21),
PointF(x+s*22,y+s*19),
PointF(x+s*19,y+s*16),
PointF(x+s*17,y+s*16),
PointF(x+s*17,y+s*14),
PointF(x+s*15,y+s*14),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*6,y+s*8),
PointF(x+s*7,y+s*7),
PointF(x+s*8,y+s*8),
PointF(x+s*7,y+s*9),
PointF(x+s*6,y+s*8),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 1: {
{ PointF pts[] = {
PointF(x+s*12,y+s*3),
PointF(x+s*9,y+s*4),
PointF(x+s*8,y+s*7),
PointF(x+s*9,y+s*10),
PointF(x+s*12,y+s*11),
PointF(x+s*15,y+s*10),
PointF(x+s*16,y+s*7),
PointF(x+s*15,y+s*4),
PointF(x+s*12,y+s*3),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*4,y+s*21),
PointF(x+s*4,y+s*18),
PointF(x+s*6,y+s*15),
PointF(x+s*9,y+s*14),
PointF(x+s*15,y+s*14),
PointF(x+s*18,y+s*15),
PointF(x+s*20,y+s*18),
PointF(x+s*20,y+s*21),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 2: {
{ PointF pts[] = {
PointF(x+s*6,y+s*6),
PointF(x+s*18,y+s*18),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*18,y+s*6),
PointF(x+s*6,y+s*18),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 3: {
{ PointF pts[] = {
PointF(x+s*9,y+s*5),
PointF(x+s*16,y+s*12),
PointF(x+s*9,y+s*19),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 4: {
{ PointF pts[] = {
PointF(x+s*5,y+s*10),
PointF(x+s*19,y+s*10),
PointF(x+s*19,y+s*21),
PointF(x+s*5,y+s*21),
PointF(x+s*5,y+s*10),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*8,y+s*10),
PointF(x+s*8,y+s*7),
PointF(x+s*9,y+s*4),
PointF(x+s*12,y+s*3),
PointF(x+s*15,y+s*4),
PointF(x+s*16,y+s*7),
PointF(x+s*16,y+s*10),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*12,y+s*14),
PointF(x+s*12,y+s*17),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 5: {
{ PointF pts[] = {
PointF(x+s*4,y+s*12),
PointF(x+s*9,y+s*17),
PointF(x+s*20,y+s*6),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 6: {
{ PointF pts[] = {
PointF(x+s*4,y+s*6),
PointF(x+s*20,y+s*6),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*9,y+s*6),
PointF(x+s*9,y+s*3),
PointF(x+s*15,y+s*3),
PointF(x+s*15,y+s*6),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*6,y+s*7),
PointF(x+s*7,y+s*21),
PointF(x+s*17,y+s*21),
PointF(x+s*18,y+s*7),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*10,y+s*10),
PointF(x+s*10,y+s*17),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*14,y+s*10),
PointF(x+s*14,y+s*17),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 7: {
{ PointF pts[] = {
PointF(x+s*2,y+s*12),
PointF(x+s*5,y+s*8),
PointF(x+s*9,y+s*6),
PointF(x+s*15,y+s*6),
PointF(x+s*19,y+s*8),
PointF(x+s*22,y+s*12),
PointF(x+s*19,y+s*16),
PointF(x+s*15,y+s*18),
PointF(x+s*9,y+s*18),
PointF(x+s*5,y+s*16),
PointF(x+s*2,y+s*12),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*12,y+s*9),
PointF(x+s*9,y+s*12),
PointF(x+s*12,y+s*15),
PointF(x+s*15,y+s*12),
PointF(x+s*12,y+s*9),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
case 8: {
{ PointF pts[] = {
PointF(x+s*12,y+s*5),
PointF(x+s*12,y+s*19),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
{ PointF pts[] = {
PointF(x+s*5,y+s*12),
PointF(x+s*19,y+s*12),
}; g.DrawLines(&pen,pts,int(sizeof(pts)/sizeof(pts[0]))); }
break; }
} }
