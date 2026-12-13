#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

static const float pi = 3.14159265f;
typedef struct { float x,y,z; } Vec;
typedef struct { float x,z; } Point2;
typedef struct { Vec lo,hi; } Bounds;
