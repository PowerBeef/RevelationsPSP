#pragma once
#include "labels.h"
static void overlay(View v) {
    const unsigned sea = 0xffcadc69, white = 0xffeeeeeb, dark = 0xe8211911;
    used = 0;
    if (v.help) {
        rect(92, 48, 296, 176, dark);
        rect(92, 48, 3, 176, sea);
        label(112, 64, "DECK STUDY      PAUSED", sea);
        label(112, 88, "STICK    ORBIT", white);
        label(112,104, "L STICK  PAN", white);
        label(112,120, "R HOLD   INSPECT", white);
        label(112,136, "UP DOWN  ZOOM", white);
        label(112,152, "CIRCLE   RESET", white);
        label(112,168, "TRIANGLE HIDE HUD", white);
        label(112,192, "START    RESUME", sea);
    } else if (!v.hide) {
        rect(12, 12, 114, 22, dark);
        rect(12, 12, 3, 22, sea);
        label(22, 18, v.plan ? "PLAN VIEW" : v.inspect ? "INSPECT" : "DECK STUDY", sea);
        rect(12, 238, 234, 22, dark);
        label(22, 244, v.plan ? "SELECT BACK    START HELP" : "SELECT PLAN    START HELP", white);
    }
    if (v.inspect && !v.help) {
        for (int i=-1; i<=1; i+=2) {
            rect(239+i*10,135,4,2,sea);
            rect(239,135+i*10,2,4,sea);
        }
    }
    flush_ui();
}
