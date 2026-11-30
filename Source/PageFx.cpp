#include "PageFx.h"
#include <cmath>

namespace hz
{
namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
    inline float onePoleCoef (float hz, double sr) { return 1.0f - std::exp (-twoPi * hz / (float) sr); }
}

// ================================================================ TAPE

void TapeStage::prepare (double sampleRate)
{
    sr = sampleRate;
    int size = 1;
    while (size < (int) (sr * 12.0)) size <<= 1;   // room for a slow tape stop
    for (auto& b : buf) b.assign ((size_t) size, 0.0f);
    mask = size - 1;
    reset();
}

void TapeStage::reset()
{
    for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f);
    write = 0; readPos = 0.0; speed = 1.0f; stopping = false;
    lp[0] = lp[1] = hp[0] = hp[1] = hissLp = 0.0f;
    wasActive = false;
}

void TapeStage::process (juce::AudioBuffer<float>& b, const TapeParams& p)
{
    const bool active = isActive (p);
    if (! active && ! wasActive) return;
    if (active && ! wasActive) { reset(); wasActive = true; }

    const int n = b.getNumSamples(), chans = juce::jmin (2, b.getNumChannels());
    const float baseDelay = (float) (0.004 * sr);                       // the "head gap" the wobble swings around
    const float wowDepth = p.wow * (float) (0.0035 * sr);               // up to ~3.5 ms of swing (~ +/-20 cents)
    const float flDepth = p.flutter * (float) (0.00025 * sr);
    const double wowInc = 0.55 / sr, flInc = 7.3 / sr;
    const float lpHz = 20000.0f * std::pow (0.12f, p.age), hpHz = 15.0f + 240.0f * p.age * p.age;
    const float lpA = onePoleCoef (juce::jmin (lpHz, (float) sr * 0.45f), sr), hpA = onePoleCoef (hpHz, sr);
    const float drv = 1.0f + p.drive * 7.0f, comp = 1.0f / std::tanh (drv);
    const float hissGain = p.hiss * p.hiss * 0.03f;
    const float stopStep = 1.0f / juce::jmax (1.0f, p.stopMs * 0.001f * (float) sr);

    for (int i = 0; i < n; ++i)
    {
        // varispeed for tape stop: read speed ramps to 0, then back to 1 (and snaps to the live signal)
        if (p.stop) { speed = juce::jmax (0.0f, speed - stopStep); stopping = true; }
        else if (stopping) { speed = juce::jmin (1.0f, speed + stopStep * 2.0f); if (speed >= 1.0f) stopping = false; }

        for (int c = 0; c < chans; ++c) buf[c][(size_t) write] = b.getSample (c, i);

        drift += (driftTarget - drift) * 0.00005f;
        if ((write & 4095) == 0) driftTarget = noise();

        const float wobble = wowDepth * (0.75f * std::sin (twoPi * (float) wowPh) + 0.25f * drift)
                           + flDepth * std::sin (twoPi * (float) flPh);
        wowPh += wowInc * (1.0 + 0.3 * drift); if (wowPh >= 1.0) wowPh -= 1.0;
        flPh += flInc;  if (flPh >= 1.0) flPh -= 1.0;

        double rp;
        if (stopping)
        {
            readPos += speed;                       // the tape slows down behind the write head
            rp = readPos;
        }
        else
        {
            readPos = (double) write - baseDelay;   // locked to the live signal
            rp = readPos - wobble;
        }

        const int i0 = (int) std::floor (rp);
        const float fr = (float) (rp - i0);
        const float stopGain = stopping ? juce::jlimit (0.0f, 1.0f, speed * 4.0f) : 1.0f;
        const float h = noise() * hissGain;
        hissLp += (h - hissLp) * 0.35f;

        for (int c = 0; c < chans; ++c)
        {
            const auto& d = buf[c];
            float x = d[(size_t) (i0 & mask)] + (d[(size_t) ((i0 + 1) & mask)] - d[(size_t) (i0 & mask)]) * fr;
            if (p.drive > 0.001f) x = std::tanh (x * drv) * comp * (1.0f - 0.25f * p.drive);
            lp[c] += (x - lp[c]) * lpA;
            hp[c] += (lp[c] - hp[c]) * hpA;
            x = lp[c] - hp[c];
            b.setSample (c, i, x * stopGain + hissLp);
        }
        write = (write + 1) & mask;
    }
    if (! active && ! stopping) wasActive = false;
}

// ================================================================ FILTER

void FilterStage::prepare (double sampleRate)
{
    sr = sampleRate;
    cut.reset (sr, 0.02); res.reset (sr, 0.02);
    cut.setCurrentAndTargetValue (20000.0f); res.setCurrentAndTargetValue (0.0f);
    reset();
}

void FilterStage::reset()
{
    for (auto& ch : s) for (auto& v : ch) v = 0.0f;
    ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f;
}

void FilterStage::process (juce::AudioBuffer<float>& b, const FilterParams& p)
{
    if (p.type <= 0) { reset(); return; }
    const int n = b.getNumSamples(), chans = juce::jmin (2, b.getNumChannels());
    cut.setTargetValue (juce::jlimit (20.0f, (float) sr * 0.45f, p.cutoff));
    res.setTargetValue (juce::jlimit (0.0f, 1.0f, p.reso));
    const float drv = 1.0f + p.drive * 6.0f;

    for (int i = 0; i < n; ++i)
    {
        if (++driftCount >= 2048)
        {
            driftCount = 0;
            rng = rng * 1664525u + 1013904223u;
            driftTarget = (float) (rng >> 8) / 8388608.0f - 1.0f;
        }
        drift += (driftTarget - drift) * 0.0004f;
        const float fc = juce::jlimit (20.0f, (float) sr * 0.45f, cut.getNextValue() * std::exp2 (drift * p.drift * 0.6f));
        const float r = res.getNextValue();

        for (int c = 0; c < chans; ++c)
        {
            float x = b.getSample (c, i);
            if (p.drive > 0.001f) x = std::tanh (x * drv) / std::sqrt (drv);
            float y;
            if (p.type == 1)
            {
                // 4-pole ladder (one-pole cascade with tanh feedback)
                const float g = 1.0f - std::exp (-twoPi * fc / (float) sr);
                const float k = r * 3.9f;
                float in = std::tanh (x - k * s[c][3]);
                for (int st = 0; st < 4; ++st) { s[c][st] += g * (in - s[c][st]); in = s[c][st]; }
                y = s[c][3] * (1.0f + k * 0.35f);
            }
            else
            {
                const float g = std::tan (juce::MathConstants<float>::pi * fc / (float) sr);
                const float k = 2.0f - 1.96f * r;
                const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
                const float v3 = x - ic2[c];
                const float v1 = a1 * ic1[c] + a2 * v3;
                const float v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
                ic1[c] = 2.0f * v1 - ic1[c];
                ic2[c] = 2.0f * v2 - ic2[c];
                y = p.type == 2 ? v2 : (p.type == 3 ? v1 * k : x - k * v1 - v2);
            }
            b.setSample (c, i, y);
        }
    }
}

// ================================================================ REPEAT

void RepeatStage::prepare (double sampleRate)
{
    sr = sampleRate;
    for (auto& v : buf) v.assign ((size_t) (sr * 4.0) + 8, 0.0f);   // a 1/4 note down to 15 bpm
    current = 0; fade = 0.0f;
}

void RepeatStage::process (juce::AudioBuffer<float>& b, int division, double bpm)
{
    const int n = b.getNumSamples(), chans = juce::jmin (2, b.getNumChannels());
    if (division != current)
    {
        current = division;
        if (division > 0)
        {
            const double beats = division == 1 ? 1.0 : (division == 2 ? 0.5 : 0.25);
            len = juce::jlimit (64, (int) buf[0].size() - 1, (int) (60.0 / juce::jmax (20.0, bpm) * beats * sr));
            filled = 0; pos = 0;
        }
    }
    if (current == 0 && fade <= 0.0f) return;

    for (int i = 0; i < n; ++i)
    {
        fade = current > 0 ? juce::jmin (1.0f, fade + 0.005f) : juce::jmax (0.0f, fade - 0.005f);
        for (int c = 0; c < chans; ++c)
        {
            const float dry = b.getSample (c, i);
            float wet = dry;
            if (current > 0)
            {
                if (filled < len) buf[c][(size_t) filled] = dry;   // first pass: record and play through
                else
                {
                    wet = buf[c][(size_t) pos];
                    // tiny edge fades at the loop seam
                    const int edge = juce::jmin (64, len / 8);
                    if (pos < edge) wet *= (float) pos / (float) edge;
                    else if (pos > len - edge) wet *= (float) (len - pos) / (float) edge;
                }
            }
            else wet = dry;
            b.setSample (c, i, dry + (wet - dry) * fade);
        }
        if (current > 0)
        {
            if (filled < len) ++filled;
            else pos = (pos + 1) % len;
        }
    }
}

// ================================================================ LFO

float Lfo::advance (int shape, double hz, double seconds) noexcept
{
    const double before = phase;
    phase += hz * seconds;
    const bool wrapped = phase >= 1.0;
    phase -= std::floor (phase);
    const float p = (float) phase;
    switch (shape)
    {
        case 0: return std::sin (twoPi * p);
        case 1: return 1.0f - 4.0f * std::abs (p - 0.5f);
        case 2: return 2.0f * p - 1.0f;
        case 3: return p < 0.5f ? 1.0f : -1.0f;
        default:
            if (wrapped || before == 0.0) { rng = rng * 1664525u + 1013904223u; held = (float) (rng >> 8) / 8388608.0f - 1.0f; }
            return held;
    }
}
}
