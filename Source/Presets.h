#pragma once
#include <vector>
#include <utility>

// Färdiga ljud att börja med. Allt som inte står här får sitt grundvärde.
struct FactoryPreset { const char* name; std::vector<std::pair<const char*, float>> values; };

inline const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> p {
        { "Default", {} },
        { "Clean Shimmer", { {"mode",1}, {"cab",2}, {"gain",3}, {"bass",4.5f}, {"treble",6}, {"comp_on",1}, {"comp_amt",3.5f}, {"cho_on",1}, {"cho_rate",2.5f}, {"cho_mix",5}, {"rev_on",1}, {"rev_size",6}, {"rev_mix",3.5f} } },
        { "Edge of Breakup", { {"mode",1}, {"cab",1}, {"gain",8}, {"mid",6}, {"drv_on",1}, {"drv_gain",2}, {"drv_lvl",6}, {"rev_on",1}, {"rev_size",3}, {"rev_mix",2} } },
        { "Tight Metal", { {"mode",2}, {"gain",6}, {"bass",5.5f}, {"mid",5}, {"treble",5.5f}, {"presence",6}, {"gate",4}, {"drv_on",1}, {"drv_gain",0.5f}, {"drv_tone",6}, {"drv_lvl",7} } },
        { "Grunge Sludge", { {"mode",2}, {"cab",1}, {"gain",7}, {"bass",6}, {"mid",6.5f}, {"treble",4.5f}, {"presence",4}, {"cho_on",1}, {"cho_rate",1}, {"cho_depth",3}, {"cho_mix",2.5f} } },
        { "Singing Lead", { {"mode",3}, {"gain",6}, {"mid",6.5f}, {"gate",3.5f}, {"dly_on",1}, {"dly_time",420}, {"dly_fb",3.5f}, {"dly_mix",3}, {"dly_tape",1}, {"rev_on",1}, {"rev_mix",2.5f} } },
        { "Funky Wah", { {"mode",1}, {"cab",2}, {"gain",4}, {"comp_on",1}, {"wah_on",1}, {"wah_sens",6}, {"wah_q",6} } },
        { "Acoustic Room", { {"mode",0}, {"comp_on",1}, {"comp_amt",2.5f}, {"rev_on",1}, {"rev_size",4}, {"rev_tone",6}, {"rev_mix",3} } } };
    return p;
}
