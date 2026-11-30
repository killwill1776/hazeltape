#include "FxChain.h"

namespace hz
{
namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    int pow2Above (double n)
    {
        int s = 1;
        while (s < (int) n) s <<= 1;
        return s;
    }

    float semisToRatio (float semis) noexcept { return std::exp2 (semis / 12.0f); }
}

//==============================================================================
void DelayShifter::prepare (double sampleRate, double maxDelaySeconds, double windowSeconds)
{
    search = (int) (0.012 * sampleRate);
    const int size = pow2Above (sampleRate * (maxDelaySeconds + windowSeconds * 4.0 + 0.05) + 1024.0);
    buf.assign ((size_t) size, 0.0f);
    mask = size - 1;
    setWindow (windowSeconds * sampleRate);
    reset();
}

void DelayShifter::reset()
{
    std::fill (buf.begin(), buf.end(), 0.0f);
    write = 0;
    counter = 0;
    taps[0] = taps[1] = {};
}

void DelayShifter::setWindow (double samples)
{
    life = juce::jlimit (128, juce::jmax (128, mask / 5), (int) samples) & ~1;
}

float DelayShifter::read (float delay) const noexcept
{
    const float pos = (float) write - delay;
    const int i0 = (int) std::floor (pos);
    const float f = pos - (float) i0;
    const float a = buf[(size_t) (i0 & mask)];
    const float b = buf[(size_t) ((i0 + 1) & mask)];
    return a + f * (b - a);
}

void DelayShifter::spawn (float ratio, float baseDelay) noexcept
{
    Tap& slot = ! taps[0].live ? taps[0] : (! taps[1].live ? taps[1] : (taps[0].age > taps[1].age ? taps[0] : taps[1]));
    const Tap& other = (&slot == &taps[0]) ? taps[1] : taps[0];

    // Pitch up: the delay shrinks over the tap's life, so start it high. Down/backwards: it grows.
    const float travel = (1.0f - ratio) * (float) life;
    const float nominal = 1.0f + baseDelay + (travel < 0.0f ? -travel : 0.0f);
    float best = nominal;

    if (other.live)
    {
        // Compare both taps' recent trajectories and pick the start that lines up best.
        float stride = 2.0f - ratio;
        if (std::abs (stride) < 0.5f) stride = stride < 0.0f ? -0.5f : 0.5f;
        constexpr int points = 48;
        float ref[points], refE = 0.0f;
        for (int k = 0; k < points; ++k)
        {
            ref[k] = at ((int) (other.d + stride * 2.0f * (float) k));
            refE += ref[k] * ref[k];
        }
        if (refE > 1.0e-8f)
        {
            auto score = [&] (float d) noexcept
            {
                float dot = 0.0f, e = 1.0e-9f;
                for (int k = 0; k < points; ++k)
                {
                    const float v = at ((int) (d + stride * 2.0f * (float) k));
                    dot += v * ref[k];
                    e += v * v;
                }
                return dot / std::sqrt (e);
            };
            float bestScore = -1.0e30f, bestOff = 0.0f;
            for (int o = 0; o <= search; o += 4)
            {
                const float sc = score (nominal + (float) o);
                if (sc > bestScore) { bestScore = sc; bestOff = (float) o; }
            }
            const float c = bestOff;
            for (float o = juce::jmax (0.0f, c - 3.0f); o <= c + 3.0f; o += 1.0f)
            {
                const float sc = score (nominal + o);
                if (sc > bestScore) { bestScore = sc; bestOff = o; }
            }
            best = nominal + bestOff;
        }
    }
    slot = { best, 0, true };
}

float DelayShifter::process (float in, float ratio, float baseDelay) noexcept
{
    buf[(size_t) write] = in;

    if (--counter <= 0)
    {
        spawn (ratio, baseDelay);
        counter = life / 2;
    }

    float out = 0.0f;
    const float step = 1.0f - ratio;
    const float minDelay = 1.0f + baseDelay;
    const float maxDelay = (float) (mask - 4);
    for (auto& t : taps)
    {
        if (! t.live) continue;
        // sin^2 windows half a life apart sum to exactly 1.
        const float g = 0.5f - 0.5f * std::cos (twoPi * (float) t.age / (float) life);
        out += read (juce::jlimit (minDelay, maxDelay, t.d)) * g;
        t.d += step;
        if (++t.age >= life) t.live = false;
    }

    write = (write + 1) & mask;
    return out;
}

//==============================================================================
void Svf::set (float cutoff, float q, double sr) noexcept
{
    g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (10.0f, (float) sr * 0.49f, cutoff) / (float) sr);
    k = 1.0f / juce::jmax (0.1f, q);
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void Svf::tick (float x, float& lp, float& bp, float& hp) noexcept
{
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    lp = v2; bp = v1; hp = x - k * v1 - v2;
}

//==============================================================================
void FxChain::prepare (double sampleRate, int)
{
    sr = sampleRate;
    for (auto& s : shift)   s.prepare (sr, 0.0, 0.06);
    for (auto& s : octave)  s.prepare (sr, 0.0, 0.05);
    for (auto& s : reverse) s.prepare (sr, 0.0, 0.30);
    for (auto& s : head)    s.prepare (sr, 1.0, 0.12);

    wobbleMask = pow2Above (sr * 0.02) - 1;
    for (auto& b : wobbleBuf) b.assign ((size_t) wobbleMask + 1, 0.0f);
    haasMask = pow2Above (sr * 0.02) - 1;
    haas.assign ((size_t) haasMask + 1, 0.0f);
    echoMask = pow2Above (sr * 3.2) - 1;
    for (auto& b : echo) b.assign ((size_t) echoMask + 1, 0.0f);

    for (auto* v : { &sBlend, &sOct, &sWidth, &sTone, &sWobble, &sDelay, &sPitchMix, &sSmash })
        v->reset (sr, 0.03);
    sEchoSamples.reset (sr, 0.25);
    sEchoSamples.setCurrentAndTargetValue ((float) (sr * 0.5));
    reset();
}

void FxChain::reset()
{
    for (auto* arr : { &shift, &octave, &reverse, &head })
        for (auto& s : *arr) s.reset();
    for (auto& f : lowpass) f.reset();
    for (auto& f : highpass) f.reset();
    for (auto& f : echoTone) f.reset();
    for (auto& b : wobbleBuf) std::fill (b.begin(), b.end(), 0.0f);
    std::fill (haas.begin(), haas.end(), 0.0f);
    for (auto& b : echo) std::fill (b.begin(), b.end(), 0.0f);
    headFb = { 0.0f, 0.0f };
    headJump = { 0.0f, 0.0f };
    env = 0.0f;
    reverseMix = 0.0f;
}

float FxChain::nextRandom() noexcept
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float) (rng & 0xffffff) / (float) 0xffffff;
}

void FxChain::process (juce::AudioBuffer<float>& buffer, const FxParams& p)
{
    const int n = buffer.getNumSamples();
    float* l = buffer.getWritePointer (0);
    float* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : l;

    processWarp (l, r, n, p);
    processPitch (l, r, n, p);
    processSmash (l, r, n, p);
}

//==============================================================================
// WARP
void FxChain::processWarp (float* l, float* r, int n, const FxParams& p)
{
    sBlend.setTargetValue (juce::jlimit (0.0f, 1.0f, p.wBlend));
    sOct.setTargetValue (p.wOctave > 0 ? 1.0f : 0.0f);
    sWidth.setTargetValue (juce::jlimit (0.0f, 1.0f, p.wWidth));
    sTone.setTargetValue (juce::jlimit (-1.0f, 1.0f, p.wTone));
    sWobble.setTargetValue (juce::jlimit (0.0f, 1.0f, p.wWobble));
    sDelay.setTargetValue (juce::jlimit (0.0f, 1.0f, p.wDelay));

    static constexpr float divBeats[6] = { 2.0f, 1.0f, 0.75f, 0.5f, 1.0f / 3.0f, 0.25f };
    const float beats = divBeats[juce::jlimit (0, 5, p.wDiv)];
    const double echoSeconds = p.wSync ? beats * 60.0 / juce::jmax (20.0, p.bpm)
                                       : juce::jlimit (0.01, 2.0, (double) p.wTimeMs * 0.001);
    sEchoSamples.setTargetValue ((float) juce::jlimit (16.0, (double) echoMask - 4.0, echoSeconds * sr));

    const float shiftRatio = semisToRatio (p.wShift);
    const bool shifting = std::abs (p.wShift) > 0.001f;
    static constexpr float octSemis[5] = { 0.0f, -24.0f, -12.0f, 12.0f, 24.0f };
    const float octRatio = semisToRatio (octSemis[juce::jlimit (0, 4, p.wOctave)]);
    const float fb = juce::jlimit (0.0f, 0.9f, p.wFeed);
    const float revStep = 1.0f / (float) (0.03 * sr);
    const float revTarget = p.wReverse ? 1.0f : 0.0f;
    const int haasDelay = (int) (0.011 * sr);
    const float wowInc = (float) (0.55 / sr), flutterInc = (float) (7.3 / sr);
    const float wowDepth = (float) (0.0022 * sr), flutterDepth = (float) (0.00032 * sr);
    echoTone[0].set (5200.0f, 0.6f, sr);
    echoTone[1].set (5200.0f, 0.6f, sr);

    for (int i = 0; i < n; ++i)
    {
        float x[2] = { l[i], r[i] };

        // Tone: underwater (resonant lowpass sinking) or telephone (band-limited and driven).
        const float t = sTone.getNextValue();
        if ((i & 31) == 0)
        {
            const float u = std::abs (t);
            if (t < 0.0f)
            {
                const float fc = 18000.0f * std::pow (220.0f / 18000.0f, u);
                for (auto& f : lowpass) f.set (fc, 0.707f + u * 1.6f, sr);
            }
            else
            {
                for (auto& f : lowpass)  f.set (20000.0f * std::pow (2600.0f / 20000.0f, u), 0.8f + u * 0.6f, sr);
                for (auto& f : highpass) f.set (20.0f * std::pow (650.0f / 20.0f, u), 0.8f + u * 0.4f, sr);
            }
            toneDrive = 1.0f + u * 5.0f;
        }
        if (std::abs (t) > 1.0e-4f)
        {
            for (int c = 0; c < 2; ++c)
            {
                float lp, bp, hp;
                if (t < 0.0f)
                {
                    lowpass[(size_t) c].tick (x[c], lp, bp, hp);
                    x[c] = lp;
                }
                else
                {
                    highpass[(size_t) c].tick (x[c], lp, bp, hp);
                    lowpass[(size_t) c].tick (hp, lp, bp, hp);
                    x[c] = std::tanh (lp * toneDrive) / std::sqrt (toneDrive);
                }
            }
        }

        // Wobble: wow + flutter + slow drift on a short modulated delay. Zero depth = dry.
        const float wob = sWobble.getNextValue();
        wowPhase += wowInc; if (wowPhase >= 1.0) wowPhase -= 1.0;
        flutterPhase += flutterInc; if (flutterPhase >= 1.0) flutterPhase -= 1.0;
        if ((i & 255) == 0) wobbleDriftTarget = nextRandom() * 2.0f - 1.0f;
        wobbleDrift += (wobbleDriftTarget - wobbleDrift) * 0.0005f;
        for (int c = 0; c < 2; ++c) wobbleBuf[c][(size_t) wobbleWrite] = x[c];
        if (wob > 1.0e-4f)
        {
            const float d = 1.0f + wob * (wowDepth * (1.0f + std::sin (twoPi * (float) wowPhase) + 0.4f * wobbleDrift)
                                          + flutterDepth * (1.0f + std::sin (twoPi * (float) flutterPhase)));
            const float pos = (float) wobbleWrite - d;
            const int i0 = (int) std::floor (pos);
            const float f = pos - (float) i0;
            for (int c = 0; c < 2; ++c)
            {
                const auto& b = wobbleBuf[c];
                const float a = b[(size_t) (i0 & wobbleMask)], bb = b[(size_t) ((i0 + 1) & wobbleMask)];
                x[c] = a + f * (bb - a);
            }
        }
        wobbleWrite = (wobbleWrite + 1) & wobbleMask;

        // Shift with original/shifted balance, plus an optional octave layer.
        const float blend = sBlend.getNextValue();
        const float octLevel = sOct.getNextValue();
        for (int c = 0; c < 2; ++c)
        {
            const float sh = shift[(size_t) c].process (x[c], shiftRatio);
            const float oc = octave[(size_t) c].process (x[c], octRatio);
            const float shifted = shifting ? sh : x[c];
            x[c] = x[c] * (1.0f - blend) + shifted * blend + oc * 0.6f * octLevel;
        }

        // Reverse: 300 ms chunks played backwards.
        reverseMix += juce::jlimit (-revStep, revStep, revTarget - reverseMix);
        for (int c = 0; c < 2; ++c)
        {
            const float rv = reverse[(size_t) c].process (x[c], -1.0f);
            x[c] += (rv - x[c]) * reverseMix;
        }

        // Width: delayed mid fed into the side only, so the mono sum never changes.
        const float mid = 0.5f * (x[0] + x[1]);
        haas[(size_t) haasWrite] = mid;
        const float side = haas[(size_t) ((haasWrite - haasDelay) & haasMask)] * sWidth.getNextValue() * 0.8f;
        haasWrite = (haasWrite + 1) & haasMask;
        x[0] += side;
        x[1] -= side;

        // Tempo-synced ping-pong echo with a darkened feedback path.
        const float mix = sDelay.getNextValue();
        const float ds = sEchoSamples.getNextValue();
        float eo[2];
        for (int c = 0; c < 2; ++c)
        {
            const float pos = (float) echoWrite - ds;
            const int i0 = (int) std::floor (pos);
            const float f = pos - (float) i0;
            const auto& b = echo[c];
            const float a = b[(size_t) (i0 & echoMask)], bb = b[(size_t) ((i0 + 1) & echoMask)];
            float lp, bp, hp;
            echoTone[c].tick (a + f * (bb - a), lp, bp, hp);
            eo[c] = lp;
        }
        echo[0][(size_t) echoWrite] = (mix > 0.0f ? 0.5f * (x[0] + x[1]) : 0.0f) + fb * eo[1];
        echo[1][(size_t) echoWrite] = fb * eo[0];
        echoWrite = (echoWrite + 1) & echoMask;

        l[i] = x[0] + eo[0] * mix;
        r[i] = x[1] + eo[1] * mix;
    }
}

//==============================================================================
// PITCH: two delay heads, each pitch-shifting what it hears. Feedback re-shifts every repeat.
void FxChain::processPitch (float* l, float* r, int n, const FxParams& p)
{
    sPitchMix.setTargetValue (juce::jlimit (0.0f, 1.0f, p.pMix));
    const float delay = (float) (juce::jlimit (0.0f, 1000.0f, p.pDelayMs) * 0.001 * sr);
    const float fb = juce::jlimit (0.0f, 0.95f, p.pFeed);
    const double stepLen = p.pSync ? 0.5 * 60.0 / juce::jmax (20.0, p.bpm) * sr
                                   : juce::jlimit (0.03, 2.0, (double) p.pRateMs * 0.001) * sr;
    const float window = (float) ((p.pReverse ? 0.16 : 0.08) * sr);
    for (auto& h : head) h.setWindow (window);
    static constexpr float jumps[7] = { 12.0f, -12.0f, 7.0f, -5.0f, 5.0f, 19.0f, 24.0f };

    float ratio[2];
    auto updateRatios = [&]
    {
        const float dir = p.pReverse ? -1.0f : 1.0f;
        ratio[0] = dir * semisToRatio (p.pHead1 + headJump[0]);
        ratio[1] = dir * semisToRatio (p.pHead2 + headJump[1]);
    };
    updateRatios();

    for (int i = 0; i < n; ++i)
    {
        stepCounter += 1.0;
        if (stepCounter >= stepLen)
        {
            stepCounter -= stepLen;
            for (auto& j : headJump)
                j = (p.pRandom > 0.0f && nextRandom() < p.pRandom) ? jumps[(int) (nextRandom() * 6.99f)] : 0.0f;
            updateRatios();
        }

        const float m = 0.5f * (l[i] + r[i]);
        float o[2];
        for (int h = 0; h < 2; ++h)
        {
            o[h] = head[(size_t) h].process (m + headFb[(size_t) h] * fb, ratio[h], delay);
            headFb[(size_t) h] = std::tanh (o[h]);
        }
        const float mix = sPitchMix.getNextValue();
        l[i] += mix * (0.8f * o[0] + 0.3f * o[1]);
        r[i] += mix * (0.3f * o[0] + 0.8f * o[1]);
    }
}

//==============================================================================
// SMASH: a fast, hard compressor on a copy, blended under the dry signal.
void FxChain::processSmash (float* l, float* r, int n, const FxParams& p)
{
    sSmash.setTargetValue (juce::jlimit (0.0f, 1.0f, p.sMix));
    if (sSmash.getTargetValue() <= 0.0f && ! sSmash.isSmoothing())
    {
        env = 0.0f;
        smashReductionDb.store (0.0f);
        return;
    }

    const float drive = juce::Decibels::decibelsToGain (juce::jlimit (0.0f, 36.0f, p.sDrive));
    const float att = std::exp (-1.0f / (float) (0.0004 * sr));
    const float rel = std::exp (-1.0f / (float) (juce::jlimit (5.0f, 2000.0f, p.sRelease) * 0.001 * sr));
    constexpr float thrDb = -20.0f, ratio = 12.0f, makeup = 3.5f;
    float maxGr = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const float a = l[i] * drive, b = r[i] * drive;
        const float x = juce::jmax (std::abs (a), std::abs (b));
        env = x > env ? x + (env - x) * att : x + (env - x) * rel;

        float gain = 1.0f;
        const float envDb = juce::Decibels::gainToDecibels (env, -120.0f);
        if (envDb > thrDb)
        {
            const float grDb = (envDb - thrDb) * (1.0f - 1.0f / ratio);
            gain = juce::Decibels::decibelsToGain (-grDb);
            maxGr = juce::jmax (maxGr, grDb);
        }

        const float mix = sSmash.getNextValue();
        l[i] += mix * 0.7f * std::tanh (a * gain * makeup);
        r[i] += mix * 0.7f * std::tanh (b * gain * makeup);
    }
    smashReductionDb.store (maxGr);
}
}
