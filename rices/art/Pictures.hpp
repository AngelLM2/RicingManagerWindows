#pragma once

#include "Canvas.hpp"

// The pictures of the official rices: a few large shapes each, like cut paper. `t` (0..1) is where the
// picture's loop is, for those that move: 1 leads back to 0.
namespace rmw::art
{

void drawTokyo(Canvas& canvas, float t);  // rings around a low moon, breathing
void drawDiva(Canvas& canvas, float t);   // stage curtains of light, swaying
void drawSakura(Canvas& canvas, float t); // hills at dawn
void drawMocha(Canvas& canvas, float t);  // round hills, one of them awake
void drawBlink(Canvas& canvas, float t);  // the app's little ones, looking at you
void drawFjord(Canvas& canvas, float t);  // folded mountains under a pale sun
void drawMatcha(Canvas& canvas, float t); // terraces of tea, and a cup of it
void drawEmber(Canvas& canvas, float t);  // embers going up and down
void drawLilac(Canvas& canvas, float t);  // a paper flower

// The app's face: a black M with two eyes, one of them orange, `size` units wide, its corner at `at`.
void drawFace(Canvas& canvas, Point at, float size);

} // namespace rmw::art
