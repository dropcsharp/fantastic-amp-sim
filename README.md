# Dropcsharp's Fantastic Amp Sim

En enkel gitarr-amp-sim för Mac och Windows, som eget program och som plugin (VST3, AU).
Made by Lindberg Digital.

| Fil | Vad den gör |
|---|---|
| `Source/AmpEngine.h` | Ljudet: dist, EQ, kabinett |
| `Source/InputTools.h` | Noise gate, transponering, stämapparat |
| `Source/Pedals.h` | Alla pedaler |
| `Source/Cloner.h` | Kloningen: hittar amp, gain, rum och IR |
| `Source/CloneSession.h` | Inspelning och uppspelning i Clone-vyn |
| `Source/Presets.h` | Färdiga startljud |
| `Source/NamAmp.*` | Spelar upp `.nam`-filer |
| `Source/PluginProcessor.*` | Kopplar rattarna till ljudet, laddar filer |
| `Source/PluginEditor.*` | Hur det ser ut |
| `Tests/AmpTest.cpp` | Automatiskt ljudtest |

## Plan
1. [x] Ampar, rattar, IR och NAM
2. [x] Noise gate, stämapparat, transponering
   [x] Pedaler och presets
3. [x] Kloning
4. [x] Post-processor (kompressor, limiter, EQ)
5. [ ] Slutlig design

## Licens
AGPLv3. Bygger på [JUCE](https://juce.com) (AGPLv3), Steinberg ASIO (GPLv3) och VST3 (MIT),
[NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) (MIT), AudioDSPTools (MIT, resampler av Surge Synth Team), Eigen (MPL2).
ASIO is a trademark and software of Steinberg Media Technologies GmbH.
