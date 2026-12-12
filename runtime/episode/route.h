#pragma once
#include "game.h"

// World-space turn points for the optional chart and the regression run.
static const Point2 deck_path[]={{-4.35f,181.04f},{-7.56f,181.04f},{-7.56f,178.6f},{-7.56f,171.15f},{-4.65f,172},
    {-4.65f,177.95f},{4.88f,177.95f},{4.88f,169.25f}};
static const Point2 cargo_path[]={{4.88f,166.75f},{4.48f,163.98f},{4.0f,158.02f},{-4.12f,157.53f}};
static const Point2 hall_path[]={{-6.6f,157.5f},{-17,157.5f},{-17,142.08f}};
static const Point2 store_path[]={{-16.97f,139.3f},{-16.97f,137.05f},{-13.15f,137.05f},
    {-13.15f,132.3f},{-16.24f,132.3f},{-16.24f,131.35f}};
static const Point2 lower_path[]={{-16.24f,129},{-16.24f,124.35f},{-20.75f,124.35f},
    {-20.75f,111.2f},{-16.1f,111.2f},{-16.1f,99.6f},{-5.98f,99.6f},
    {-5.98f,122.03f},{-5.1f,122.03f}};
static const Point2 dining_path[]={{-2.9f,122.03f},{-.45f,122.03f},{-.45f,114},
    {4,114},{4,125.63f},{-2.5f,125.63f},{-2.5f,128.8f},{-3.1f,128.8f},{-3.1f,129.7f}};
static const Point2 galley_path[]={{-3.11f,132.1f},{-4.25f,132.8f},{-4.25f,136.6f},
    {-2.17f,137.05f}};
typedef struct { const Point2 *points; unsigned count; Point2 center; float scale; } Route;
#define PATH(a) a,sizeof(a)/sizeof(*a)
static const Route routes[]={
    {PATH(deck_path),{0,175.4f},13.f},
    {PATH(cargo_path),{1.4f,161.98f},15.f},
    {PATH(hall_path),{-11.8f,149.75f},10.3f},
    {PATH(store_path),{-16,135},15.f},
    {PATH(lower_path),{-13,114.5f},5.8f},
    {PATH(dining_path),{1,120},8.f},
    {PATH(galley_path),{-1,137.6f},12.f}
};
#undef PATH
