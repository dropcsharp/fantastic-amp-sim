#include "NamAmp.h"
#include <cstring>
#include <iostream>
#include <vector>
#include "NAM/get_dsp.h"
#include "NAM/convnet.h"
#include "NAM/container.h"
#include "NAM/lstm.h"
#include "NAM/linear.h"
#include "NAM/sequential.h"
#include "NAM/wavenet/model.h"
// Resamplern är hämtad ur ett annat ramverk och saknar två småsaker, som vi fyller i.
namespace iplug { constexpr double PI = 3.14159265358979323846; }
#define DEFAULT_BLOCK_SIZE 1024
#include "dsp/ResamplingContainer/ResamplingContainer.h"

// NAM anmäler sina modelltyper vid programstart. Länkaren kastar annars bort dem
// som "oanvända", så vi pekar på dem här för att de ska följa med.
static const void* const keepNamTypes[] = {
    (const void*) &nam::wavenet::create_config, (const void*) &nam::lstm::create_config,
    (const void*) &nam::convnet::create_config, (const void*) &nam::linear::create_config,
    (const void*) &nam::container::create_config, (const void*) &nam::sequential::create_config };

struct NamAmp::Model
{
    std::unique_ptr<nam::DSP> net;
    std::unique_ptr<::dsp::ResamplingContainer<float, 1, 12>> resampler;   // bara om ljudkortet kör annan hastighet
    std::vector<float> out;
    float level = 1;
};

NamAmp::NamAmp()
{
    // "volatile" tvingar kompilatorn att verkligen läsa varje rad i listan ovan.
    // Utan det stryks listan, och då går inga .nam-filer att ladda.
    static const void* volatile sink = nullptr;
    for (auto* type : keepNamTypes) sink = type;
    juce::ignoreUnused (sink);
}
NamAmp::~NamAmp() = default;

std::unique_ptr<NamAmp::Model> NamAmp::make (const juce::File& f) const
{
    auto m = std::make_unique<Model>();
   #if JUCE_WINDOWS     // så att mappar med å, ä och ö fungerar
    m->net = nam::get_dsp (std::filesystem::path (f.getFullPathName().toWideCharPointer()));
   #else
    m->net = nam::get_dsp (std::filesystem::path (f.getFullPathName().toRawUTF8()));
   #endif
    if (m->net == nullptr || m->net->NumInputChannels() != 1 || m->net->NumOutputChannels() != 1)
        throw std::runtime_error ("Unsupported model");
    double rate = m->net->GetExpectedSampleRate();
    if (rate <= 0) rate = 48000;
    int inner = block;
    if (std::abs (rate - sr) > 1)
    {
        m->resampler = std::make_unique<::dsp::ResamplingContainer<float, 1, 12>> (rate);
        m->resampler->Reset (sr, block);
        inner = (int) std::ceil (block * rate / sr) + 8;
    }
    m->net->Reset (rate, inner);
    m->out.assign ((size_t) block, 0.0f);
    if (m->net->HasLoudness())      // alla ampar ska spela ungefär lika starkt
        m->level = juce::jlimit (0.05f, 20.0f, (float) std::pow (10.0, (-18.0 - m->net->GetLoudness()) / 20.0));
    return m;
}

void NamAmp::prepare (double sampleRate, int maxBlock)
{
    const bool changed = sampleRate != sr || maxBlock != block;
    sr = sampleRate;
    block = maxBlock;
    if (changed && loaded) load (current);
}

juce::String NamAmp::load (const juce::File& f)
{
    try
    {
        auto fresh = make (f);          // tungt jobb utanför låset, så ljudet inte hackar
        const int lat = fresh->resampler ? fresh->resampler->GetLatency() : 0;
        { const juce::SpinLock::ScopedLockType l (lock); std::swap (model, fresh); }
        current = f; latency = lat; loaded = true;
        return {};
    }
    catch (const std::exception& e) { return juce::String (e.what()).substring (0, 160); }
}

void NamAmp::clear()
{
    std::unique_ptr<Model> old;
    loaded = false; latency = 0;
    const juce::SpinLock::ScopedLockType l (lock);
    std::swap (model, old);
}

void NamAmp::process (float* x, int n)
{
    const juce::SpinLock::ScopedTryLockType l (lock);
    if (! l.isLocked() || model == nullptr || n > (int) model->out.size()) { juce::FloatVectorOperations::clear (x, n); return; }
    float* in[] = { x };
    float* out[] = { model->out.data() };
    if (model->resampler)
        model->resampler->ProcessBlock (in, out, n, [d = model->net.get()] (float** i, float** o, int k) { d->process (i, o, k); });
    else
        model->net->process (in, out, n);
    juce::FloatVectorOperations::copyWithMultiply (x, out[0], model->level, n);
}
