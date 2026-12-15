(() => {
    "use strict";

    const CFG = window.VOCALMOOD_CONFIG || {};

    // =========================================================================
    // 1. Exact 8 Factory Presets (1:1 match with C++ Source/PresetManager.h)
    // =========================================================================
    const TEXTURE_NAMES = ["VINYL", "TAPE", "STATIC", "ROOM"];
    const DEVICE_PROFILES = [
        // 0: Telephone
        { name: "TELEPHONE",  hpf: 340, lpf: 3300,  p1Hz: 1850, p1Q: 2.55, p1Db: 8.5,  p2Hz: 780,  p2Q: 1.4, p2Db: -2.5, driveBias: 1.25, mono: true  },
        // 1: AM Radio
        { name: "AM RADIO",   hpf: 240, lpf: 4100,  p1Hz: 2100, p1Q: 2.00, p1Db: 5.5,  p2Hz: 920,  p2Q: 1.6, p2Db:  4.2, driveBias: 1.15, mono: true  },
        // 2: Megaphone
        { name: "MEGAPHONE",  hpf: 520, lpf: 3500,  p1Hz: 1650, p1Q: 3.10, p1Db: 10.5, p2Hz: 2850, p2Q: 2.2, p2Db:  3.5, driveBias: 1.65, mono: true  },
        // 3: Dictaphone
        { name: "DICTAPHONE", hpf: 290, lpf: 4800,  p1Hz: 2400, p1Q: 1.90, p1Db: 6.0,  p2Hz: 420,  p2Q: 1.1, p2Db: -3.0, driveBias: 1.10, mono: true  },
        // 4: Vinyl
        { name: "VINYL",      hpf: 55,  lpf: 12800, p1Hz: 220,  p1Q: 0.90, p1Db: 2.8,  p2Hz: 3400, p2Q: 1.1, p2Db: -1.8, driveBias: 0.90, mono: false },
        // 5: Cassette
        { name: "CASSETTE",   hpf: 72,  lpf: 9200,  p1Hz: 125,  p1Q: 1.25, p1Db: 3.2,  p2Hz: 2600, p2Q: 0.9, p2Db:  1.5, driveBias: 1.05, mono: false }
    ];

    const PRESETS = [
        { name: "1940s AM Radio",             device: 1, bandwidth: 88, drive: 46, wobble: 16, texture: 42, textureType: 2, space: 18, duck: 38, mix: 100 },
        { name: "Dusty Vinyl Intro",          device: 4, bandwidth: 76, drive: 34, wobble: 28, texture: 58, textureType: 0, space: 26, duck: 45, mix: 92  },
        { name: "Lo-Fi Cassette",             device: 5, bandwidth: 82, drive: 42, wobble: 62, texture: 50, textureType: 1, space: 22, duck: 35, mix: 95  },
        { name: "Telephone Call",             device: 0, bandwidth: 95, drive: 52, wobble: 4,  texture: 16, textureType: 2, space: 6,  duck: 20, mix: 100 },
        { name: "Late Night Podcast / Booth", device: 4, bandwidth: 22, drive: 18, wobble: 0,  texture: 12, textureType: 3, space: 16, duck: 55, mix: 78  },
        { name: "Megaphone / Protest",        device: 2, bandwidth: 92, drive: 82, wobble: 8,  texture: 24, textureType: 2, space: 38, duck: 30, mix: 100 },
        { name: "Dreamy Memory",              device: 5, bandwidth: 68, drive: 24, wobble: 74, texture: 36, textureType: 3, space: 84, duck: 62, mix: 88  },
        { name: "VHS Documentary",            device: 3, bandwidth: 72, drive: 32, wobble: 36, texture: 44, textureType: 1, space: 28, duck: 40, mix: 92  }
    ];

    // =========================================================================
    // 2. Application State
    // =========================================================================
    const state = {
        presetIndex: 0,
        device: 1,
        bandwidth: 88,
        drive: 46,
        wobble: 16,
        texture: 42,
        textureType: 2,
        space: 18,
        duck: 38,
        mix: 100,
        bypass: false,
        loop: true,
        isPlaying: false,
        isLoading: false,
        audioBuffer: null,
        playbackOffset: 0,
        playStartedAt: 0,
        duration: 0
    };

    // =========================================================================
    // 3. Modeled Device EQ Analytic Math (matches VocalMoodDSP.h v1.1)
    // =========================================================================
    function computeBandwidthCurve(bw01, devIdx = state.device) {
        const bw = Math.max(0, Math.min(1, bw01));
        const p = DEVICE_PROFILES[devIdx] || DEVICE_PROFILES[1];
        const hpCurve = Math.pow(bw, 1.08);
        const lpCurve = Math.pow(bw, 0.92);
        return {
            hpfHz:   20.0 * Math.pow(p.hpf / 20.0, hpCurve),
            lpfHz:   20000.0 * Math.pow(p.lpf / 20000.0, lpCurve),
            peak1Hz: p.p1Hz,
            peak1Q:  0.9 + (p.p1Q - 0.9) * bw,
            peak1Db: p.p1Db * Math.pow(bw, 1.1),
            peak2Hz: p.p2Hz,
            peak2Q:  0.9 + (p.p2Q - 0.9) * bw,
            peak2Db: p.p2Db * Math.pow(bw, 1.1),
            mono:    p.mono && bw > 0.05,
            driveBias: p.driveBias
        };
    }

    function getMagnitudeDb(freqHz, bw01, devIdx = state.device) {
        const c = computeBandwidthCurve(bw01, devIdx);
        const f = Math.max(10, freqHz);

        const rHp = c.hpfHz / f;
        const hpMagSq = 1.0 / (1.0 + Math.pow(rHp, 4.0));

        const rLp = f / c.lpfHz;
        const lpMagSq = 1.0 / (1.0 + Math.pow(rLp, 4.0));

        const bellSq = (hz, q, db) => {
            if (Math.abs(db) < 0.01) return 1.0;
            const A = Math.pow(10.0, db / 40.0);
            const x = (f / hz) - (hz / f);
            const qx = q * x;
            return (A * A) * ((1.0 + (qx * qx) / (A * A)) / Math.max(1e-6, 1.0 + (qx * qx) * (A * A)));
        };

        const totalMag = Math.sqrt(Math.max(1e-9, hpMagSq * lpMagSq * bellSq(c.peak1Hz, c.peak1Q, c.peak1Db) * bellSq(c.peak2Hz, c.peak2Q, c.peak2Db)));
        return Math.max(-30, Math.min(15, 20.0 * Math.log10(totalMag)));
    }

    // =========================================================================
    // 4. Real-Time Web Audio VM-01 DSP Engine
    // =========================================================================
    let audioCtx = null;
    let speechSource = null;
    let nodes = null;
    let textureBuffers = null;
    let activeTextureSource = null;

    function createAsymmetricCurve(drive01) {
        const samples = 2048;
        const curve = new Float32Array(samples);
        const d = Math.max(0, Math.min(1, drive01));
        const preGain = 1.0 + 6.5 * Math.pow(d, 1.35);
        const postGain = 1.0 / (1.0 + 1.85 * Math.pow(d, 1.1));
        const asym = 0.18 * d;
        const crushBlend = d > 0.52 ? 0.16 * Math.pow((d - 0.52) / 0.48, 2) : 0;
        const steps = 26;

        for (let i = 0; i < samples; i++) {
            const x = (i * 2) / (samples - 1) - 1;
            const g = x * preGain;
            const biased = g + asym * (g * g) / (1.0 + Math.abs(g));
            let y = Math.tanh(biased) * postGain;
            if (crushBlend > 0) {
                const crushed = Math.round(y * steps) / steps;
                y = y * (1 - crushBlend) + crushed * crushBlend;
            }
            curve[i] = y;
        }
        return curve;
    }

    // Procedurally synthesize all 4 seamless stereo texture buffers (no external WAVs)
    function buildProceduralTextureBuffers(ctx) {
        const sr = ctx.sampleRate;
        const len = Math.floor(sr * 6.0);
        const buffers = [];

        function makePinkNoise(n) {
            const out = new Float32Array(n);
            let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
            for (let i = 0; i < n; i++) {
                const w = Math.random() * 2 - 1;
                b0 = 0.99886 * b0 + w * 0.0555179;
                b1 = 0.99332 * b1 + w * 0.0750759;
                b2 = 0.96900 * b2 + w * 0.1538520;
                b3 = 0.86650 * b3 + w * 0.3104856;
                b4 = 0.55000 * b4 + w * 0.5329522;
                b5 = -0.7616 * b5 - w * 0.0168980;
                out[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
                b6 = w * 0.115926;
            }
            return out;
        }

        function onePoleLP(data, cutoffHz) {
            const a = 1 - Math.exp(-2 * Math.PI * cutoffHz / sr);
            let z = 0;
            for (let i = 0; i < data.length; i++) {
                z += a * (data[i] - z);
                data[i] = z;
            }
        }

        function onePoleHP(data, cutoffHz) {
            const a = Math.exp(-2 * Math.PI * cutoffHz / sr);
            let prevIn = 0, prevOut = 0;
            for (let i = 0; i < data.length; i++) {
                const y = a * (prevOut + data[i] - prevIn);
                prevIn = data[i];
                prevOut = y;
                data[i] = y;
            }
        }

        function crossfadeLoop(data) {
            const xf = Math.floor(sr * 0.08);
            for (let i = 0; i < xf; i++) {
                const t = i / xf;
                data[i] = data[i] * t + data[data.length - xf + i] * (1 - t);
            }
        }

        // 0: VINYL (warm surface bed + procedural crackle & pops)
        {
            const buf = ctx.createBuffer(2, len, sr);
            const crackleDecay = Math.exp(-1 / (0.00075 * sr));
            const popDecay = Math.exp(-1 / (0.0028 * sr));
            for (let ch = 0; ch < 2; ch++) {
                const d = makePinkNoise(len);
                let cr = 0, pop = 0;
                for (let i = 0; i < len; i++) {
                    const u = Math.random();
                    if (u < 19 / sr) cr += (Math.random() * 2 - 1) * 1.45;
                    else if (u < 22.5 / sr) pop += (Math.random() * 2 - 1) * 1.05;
                    cr *= crackleDecay;
                    pop *= popDecay;
                    d[i] = d[i] * 0.16 + cr * 0.62 + pop * 0.45;
                }
                onePoleHP(d, 150);
                onePoleLP(d, 5400);
                crossfadeLoop(d);
                buf.copyToChannel(d, ch);
            }
            buffers.push(buf);
        }

        // 1: TAPE (band-limited analog cassette hiss)
        {
            const buf = ctx.createBuffer(2, len, sr);
            for (let ch = 0; ch < 2; ch++) {
                const p = makePinkNoise(len);
                for (let i = 0; i < len; i++) {
                    const w = Math.random() * 2 - 1;
                    const swirl = 0.88 + 0.12 * Math.sin((2 * Math.PI * 0.72 * i) / sr);
                    p[i] = (w * 0.44 + p[i] * 0.56) * 0.25 * swirl;
                }
                onePoleHP(p, 420);
                onePoleLP(p, 9200);
                crossfadeLoop(p);
                buf.copyToChannel(p, ch);
            }
            buffers.push(buf);
        }

        // 2: STATIC (AM radio interference & fluttering carrier sputter)
        {
            const buf = ctx.createBuffer(2, len, sr);
            const sputterDecay = Math.exp(-1 / (0.0008 * sr));
            for (let ch = 0; ch < 2; ch++) {
                const d = new Float32Array(len);
                let sp = 0;
                for (let i = 0; i < len; i++) {
                    const amFade = 0.64 + 0.36 * (
                        0.6 * Math.sin((2 * Math.PI * 1.3 * i) / sr) +
                        0.4 * Math.sin((2 * Math.PI * 3.7 * i) / sr)
                    );
                    if (Math.random() < 26 / sr) sp += (Math.random() * 2 - 1) * 1.1;
                    sp *= sputterDecay;
                    d[i] = ((Math.random() * 2 - 1) * 0.26 + sp * 0.52) * amFade;
                }
                onePoleHP(d, 620);
                onePoleLP(d, 3600);
                crossfadeLoop(d);
                buf.copyToChannel(d, ch);
            }
            buffers.push(buf);
        }

        // 3: ROOM (warm stereo-decorrelated Rain / Studio Room ambience)
        {
            const buf = ctx.createBuffer(2, len, sr);
            const dropDecay = Math.exp(-1 / (0.0026 * sr));
            for (let ch = 0; ch < 2; ch++) {
                const p = makePinkNoise(len);
                let drop = 0;
                for (let i = 0; i < len; i++) {
                    const swell = 0.86 + 0.14 * Math.sin((2 * Math.PI * 0.33 * i) / sr + ch * 1.3);
                    if (Math.random() < 14 / sr) drop += (Math.random() * 2 - 1) * 0.25;
                    drop *= dropDecay;
                    p[i] = (p[i] * 0.30 + drop * 0.16) * swell;
                }
                onePoleHP(p, 95);
                onePoleLP(p, 2100);
                crossfadeLoop(p);
                buf.copyToChannel(p, ch);
            }
            buffers.push(buf);
        }

        return buffers;
    }

    // Procedurally synthesize compact room & hallway stereo impulse responses
    function buildCompactSpaceIR(ctx, decaySeconds, brightHz) {
        const sr = ctx.sampleRate;
        const len = Math.floor(sr * decaySeconds);
        const buf = ctx.createBuffer(2, len, sr);
        const lpCoeff = 1 - Math.exp(-2 * Math.PI * brightHz / sr);

        for (let ch = 0; ch < 2; ch++) {
            const data = buf.getChannelData(ch);
            // Distinct early reflection cluster (3.7 ms – 29.5 ms)
            const erMs = ch === 0 ? [3.7, 6.9, 11.3, 15.8, 21.4, 27.9] : [4.3, 7.6, 12.1, 16.9, 22.8, 29.5];
            const erGains = [0.65, -0.52, 0.44, -0.35, 0.28, -0.22];
            erMs.forEach((ms, idx) => {
                const s = Math.floor(ms * 0.001 * sr);
                if (s < len) data[s] += erGains[idx];
            });

            // Smooth exponentially damped diffuse tail
            let lp = 0;
            const startTail = Math.floor(0.012 * sr);
            for (let i = startTail; i < len; i++) {
                const t = (i - startTail) / (len - startTail);
                const env = Math.pow(1 - t, 2.4) * 0.36;
                const noise = (Math.random() * 2 - 1) * env;
                lp += lpCoeff * (noise - lp);
                data[i] += lp;
            }
        }
        return buf;
    }

    function ensureAudioEngine() {
        if (audioCtx && nodes) return;

        const AudioContextCtor = window.AudioContext || window.webkitAudioContext;
        audioCtx = new AudioContextCtor();
        textureBuffers = buildProceduralTextureBuffers(audioCtx);

        const inputBus = audioCtx.createGain();
        const dryGain = audioCtx.createGain();
        const wetGain = audioCtx.createGain();
        const autoGain = audioCtx.createGain();

        // 1. Cascaded 24 dB/oct HPF + LPF + Dual Device Resonance Bells
        const hp1 = audioCtx.createBiquadFilter(); hp1.type = "highpass"; hp1.Q.value = 0.5412;
        const hp2 = audioCtx.createBiquadFilter(); hp2.type = "highpass"; hp2.Q.value = 1.3066;
        const lp1 = audioCtx.createBiquadFilter(); lp1.type = "lowpass";  lp1.Q.value = 0.5412;
        const lp2 = audioCtx.createBiquadFilter(); lp2.type = "lowpass";  lp2.Q.value = 1.3066;
        const bell1 = audioCtx.createBiquadFilter(); bell1.type = "peaking";
        const bell2 = audioCtx.createBiquadFilter(); bell2.type = "peaking";
        const dryAnalyser = audioCtx.createAnalyser(); dryAnalyser.fftSize = 256;
        const duckGainNode = audioCtx.createGain(); duckGainNode.gain.value = 1.0;

        // 2. Asymmetric Tube Saturation (2x oversampled)
        const shaper = audioCtx.createWaveShaper();
        shaper.oversample = "2x";
        shaper.curve = createAsymmetricCurve(state.drive / 100);

        // 3. Tape Wobble (15 ms max modulated delay + Wow/Flutter dual LFO)
        const wobbleDry = audioCtx.createGain();
        const wobbleWet = audioCtx.createGain();
        const wobbleSum = audioCtx.createGain();
        const wobbleDelay = audioCtx.createDelay(0.03);
        wobbleDelay.delayTime.value = 0.0072;

        const wowLfo = audioCtx.createOscillator();
        wowLfo.type = "sine";
        wowLfo.frequency.value = 0.65;
        const wowDepth = audioCtx.createGain();
        wowDepth.gain.value = 0;

        const flutterLfo = audioCtx.createOscillator();
        flutterLfo.type = "sine";
        flutterLfo.frequency.value = 6.1;
        const flutterDepth = audioCtx.createGain();
        flutterDepth.gain.value = 0;

        wowLfo.connect(wowDepth).connect(wobbleDelay.delayTime);
        flutterLfo.connect(flutterDepth).connect(wobbleDelay.delayTime);
        wowLfo.start();
        flutterLfo.start();

        // 4. Procedural Texture Bus (transport-gated!)
        const textureGain = audioCtx.createGain();
        textureGain.gain.value = 0;
        const textureAnalyser = audioCtx.createAnalyser();
        textureAnalyser.fftSize = 256;

        // 5. Compact Space Chamber (tight booth IR + deeper hall IR crossfaded by SPACE)
        const spaceHp = audioCtx.createBiquadFilter();
        spaceHp.type = "highpass";
        spaceHp.frequency.value = 190;

        const shortConv = audioCtx.createConvolver();
        shortConv.buffer = buildCompactSpaceIR(audioCtx, 0.28, 4400);
        const longConv = audioCtx.createConvolver();
        longConv.buffer = buildCompactSpaceIR(audioCtx, 1.35, 3200);

        const shortSpaceGain = audioCtx.createGain();
        const longSpaceGain = audioCtx.createGain();
        const postSpaceBus = audioCtx.createGain();

        // 6. Master Bus + Gentle Limiter + Output Analyser
        const masterBus = audioCtx.createGain();
        const limiter = audioCtx.createDynamicsCompressor();
        limiter.threshold.value = -2.0;
        limiter.knee.value = 8;
        limiter.ratio.value = 10;
        limiter.attack.value = 0.003;
        limiter.release.value = 0.09;

        const outAnalyser = audioCtx.createAnalyser();
        outAnalyser.fftSize = 256;

        // Wire Dry Path + Dry Envelope Analyser (for live Vocal Ducking)
        inputBus.connect(dryAnalyser);
        inputBus.connect(dryGain).connect(masterBus);

        // Wire Wet Path: Device EQ -> Shaper -> Wobble -> (+Ducked Texture & Space) -> AutoGain -> WetGain
        inputBus.connect(hp1).connect(hp2).connect(lp1).connect(lp2).connect(bell1).connect(bell2).connect(shaper);

        shaper.connect(wobbleDry).connect(wobbleSum);
        shaper.connect(wobbleDelay).connect(wobbleWet).connect(wobbleSum);

        // Texture & Space both pass through duckGainNode so vocals duck them smoothly!
        textureGain.connect(textureAnalyser);
        textureGain.connect(duckGainNode);

        wobbleSum.connect(postSpaceBus);
        wobbleSum.connect(spaceHp);
        spaceHp.connect(shortConv).connect(shortSpaceGain).connect(duckGainNode);
        spaceHp.connect(longConv).connect(longSpaceGain).connect(duckGainNode);
        duckGainNode.connect(postSpaceBus);

        postSpaceBus.connect(autoGain).connect(wetGain).connect(masterBus);
        masterBus.connect(limiter).connect(outAnalyser).connect(audioCtx.destination);

        nodes = {
            inputBus, dryGain, wetGain, autoGain, dryAnalyser, duckGainNode,
            hp1, hp2, lp1, lp2, bell1, bell2,
            shaper,
            wobbleDry, wobbleWet, wobbleDelay, wowLfo, wowDepth, flutterLfo, flutterDepth,
            textureGain, textureAnalyser,
            shortSpaceGain, longSpaceGain,
            outAnalyser
        };

        startTextureLoop(state.textureType);
        applyDspParameters(true);
    }

    function startTextureLoop(typeIdx) {
        if (!audioCtx || !nodes || !textureBuffers) return;
        if (activeTextureSource) {
            try { activeTextureSource.stop(); } catch (_) {}
            try { activeTextureSource.disconnect(); } catch (_) {}
        }
        const src = audioCtx.createBufferSource();
        src.buffer = textureBuffers[typeIdx];
        src.loop = true;
        src.connect(nodes.textureGain);
        src.start();
        activeTextureSource = src;
    }

    let lastDriveForCurve = -1;

    function applyDspParameters(immediate = false) {
        if (!audioCtx || !nodes) return;

        const now = audioCtx.currentTime;
        const tau = immediate ? 0.001 : 0.025;

        const bw = state.bandwidth / 100;
        const dr = state.drive / 100;
        const wb = state.wobble / 100;
        const tx = state.texture / 100;
        const sp = state.space / 100;
        const mx = state.mix / 100;

        // 1. Modeled Device EQ
        const c = computeBandwidthCurve(bw, state.device);
        nodes.hp1.frequency.setTargetAtTime(c.hpfHz, now, tau);
        nodes.hp2.frequency.setTargetAtTime(c.hpfHz, now, tau);
        nodes.lp1.frequency.setTargetAtTime(c.lpfHz, now, tau);
        nodes.lp2.frequency.setTargetAtTime(c.lpfHz, now, tau);
        nodes.bell1.frequency.setTargetAtTime(c.peak1Hz, now, tau);
        nodes.bell1.Q.setTargetAtTime(c.peak1Q, now, tau);
        nodes.bell1.gain.setTargetAtTime(c.peak1Db, now, tau);
        nodes.bell2.frequency.setTargetAtTime(c.peak2Hz, now, tau);
        nodes.bell2.Q.setTargetAtTime(c.peak2Q, now, tau);
        nodes.bell2.gain.setTargetAtTime(c.peak2Db, now, tau);

        // 2. Drive Waveshaper
        if (Math.abs(dr - lastDriveForCurve) > 0.008) {
            nodes.shaper.curve = createAsymmetricCurve(dr);
            lastDriveForCurve = dr;
        }

        // 3. Tape Wobble
        const wobbleEngage = Math.min(1.0, wb * 10.0);
        const depthSec = 0.0052 * Math.pow(wb, 1.25);
        nodes.wobbleDry.gain.setTargetAtTime(1.0 - wobbleEngage, now, tau);
        nodes.wobbleWet.gain.setTargetAtTime(wobbleEngage, now, tau);
        nodes.wowLfo.frequency.setTargetAtTime(0.58 + 0.35 * wb, now, tau);
        nodes.wowDepth.gain.setTargetAtTime(depthSec * 0.82, now, tau);
        nodes.flutterDepth.gain.setTargetAtTime(depthSec * 0.16, now, tau);

        // 4. Transport-Gated Procedural Texture (silent when stopped or bypassed!)
        const texActive = state.isPlaying && !state.bypass;
        const texLinear = texActive ? 0.24 * Math.pow(tx, 1.35) : 0.0;
        nodes.textureGain.gain.setTargetAtTime(texLinear, now, 0.04);

        // 5. Compact Space (Booth -> Room -> Dreamy Hallway)
        const shortAmt = 0.42 * Math.pow(sp, 0.85) * (1.0 - 0.35 * sp);
        const longAmt  = 0.62 * Math.pow(sp, 1.55);
        nodes.shortSpaceGain.gain.setTargetAtTime(shortAmt, now, tau);
        nodes.longSpaceGain.gain.setTargetAtTime(longAmt, now, tau);

        // 6. Auto-Gain & Equal-Power Dry/Wet / Bypass
        const autoGainDb = -1.4 * bw * bw + 1.6 * bw - 1.3 * sp - 0.7 * dr;
        const autoGainLin = Math.pow(10, autoGainDb / 20);
        nodes.autoGain.gain.setTargetAtTime(autoGainLin, now, tau);

        if (state.bypass) {
            nodes.dryGain.gain.setTargetAtTime(1.0, now, 0.015);
            nodes.wetGain.gain.setTargetAtTime(0.0, now, 0.015);
        } else {
            const angle = mx * (Math.PI * 0.5);
            nodes.dryGain.gain.setTargetAtTime(Math.cos(angle), now, tau);
            nodes.wetGain.gain.setTargetAtTime(Math.sin(angle), now, tau);
        }
    }

    async function loadDemoAudio() {
        if (state.audioBuffer || state.isLoading) return state.audioBuffer;
        state.isLoading = true;
        setAudioStatus("LOADING SPEECH AUDIO...");

        try {
            ensureAudioEngine();
            const url = CFG.demoAudioUrl || "assets/obama-speech.mp3";
            const resp = await fetch(url);
            if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
            const arrayBuf = await resp.arrayBuffer();
            state.audioBuffer = await audioCtx.decodeAudioData(arrayBuf);
            state.duration = state.audioBuffer.duration;
            updateTimeDisplay(0, state.duration);
            setAudioStatus("LOADED · READY TO PLAY");
            return state.audioBuffer;
        } catch (err) {
            console.error("Audio load failed:", err);
            setAudioStatus("AUDIO LOAD ERROR — SERVE OVER LOCALHOST");
            return null;
        } finally {
            state.isLoading = false;
        }
    }

    async function startPlayback(fromOffset = state.playbackOffset) {
        ensureAudioEngine();
        if (audioCtx.state === "suspended") {
            await audioCtx.resume();
        }

        const buf = await loadDemoAudio();
        if (!buf) return;

        stopSpeechNodeOnly();

        const safeOffset = buf.duration > 0 ? ((fromOffset % buf.duration) + buf.duration) % buf.duration : 0;
        const src = audioCtx.createBufferSource();
        src.buffer = buf;
        src.loop = state.loop;
        src.connect(nodes.inputBus);
        src.onended = () => {
            if (speechSource === src && !state.loop) {
                state.isPlaying = false;
                state.playbackOffset = 0;
                updatePlayButtonUI();
                applyDspParameters();
                setAudioStatus("FINISHED · CLICK PLAY TO REPLAY");
            }
        };

        src.start(0, safeOffset);
        speechSource = src;
        state.playbackOffset = safeOffset;
        state.playStartedAt = audioCtx.currentTime - safeOffset;
        state.isPlaying = true;

        updatePlayButtonUI();
        applyDspParameters();
        setAudioStatus(`PLAYING · ${PRESETS[state.presetIndex].name.toUpperCase()}`);
    }

    function stopSpeechNodeOnly() {
        if (speechSource) {
            const old = speechSource;
            speechSource = null;
            old.onended = null;
            try { old.stop(); } catch (_) {}
            try { old.disconnect(); } catch (_) {}
        }
    }

    function pausePlayback() {
        if (!state.isPlaying || !audioCtx) return;
        const elapsed = audioCtx.currentTime - state.playStartedAt;
        state.playbackOffset = state.duration > 0 ? (elapsed % state.duration) : 0;
        stopSpeechNodeOnly();
        state.isPlaying = false;

        updatePlayButtonUI();
        applyDspParameters(); // Transport gate mutes procedural noise smoothly
        setAudioStatus("PAUSED · NOISE GATED TO SILENCE");
    }

    function getCurrentPlaybackTime() {
        if (!state.isPlaying || !audioCtx || state.duration <= 0) return state.playbackOffset;
        const elapsed = audioCtx.currentTime - state.playStartedAt;
        return state.loop ? (elapsed % state.duration) : Math.min(state.duration, elapsed);
    }

    // =========================================================================
    // 5. UI Wiring, Vector Knob Rendering & Live MoodVisualizer Canvas
    // =========================================================================
    const elPlayBtn = document.getElementById("playPauseBtn");
    const elPlayIcon = document.getElementById("playIcon");
    const elPlayLabel = document.getElementById("playLabel");
    const elLoopBtn = document.getElementById("loopToggleBtn");
    const elStatusText = document.getElementById("audioStatusText");
    const elTimeCurrent = document.getElementById("timeCurrent");
    const elTimeDuration = document.getElementById("timeDuration");
    const elSeekBar = document.getElementById("seekBar");
    const elPresetSelect = document.getElementById("presetSelect");
    const elPrevPreset = document.getElementById("prevPresetBtn");
    const elNextPreset = document.getElementById("nextPresetBtn");
    const elBypassBtn = document.getElementById("bypassBtn");
    const elPresetStrip = document.getElementById("presetStrip");
    const elDeviceButtons = Array.from(document.querySelectorAll(".dev-btn"));
    const elTexButtons = Array.from(document.querySelectorAll(".tex-btn"));
    const elTexLed = document.getElementById("texActivityLed");
    const elCanvas = document.getElementById("moodCanvas");
    const knobCells = Array.from(document.querySelectorAll(".knob-cell"));

    function setAudioStatus(text) {
        if (elStatusText) elStatusText.textContent = text;
    }

    function formatTime(sec) {
        const s = Math.max(0, Math.floor(sec || 0));
        const m = Math.floor(s / 60);
        const r = s % 60;
        return `${m}:${r < 10 ? "0" : ""}${r}`;
    }

    function updateTimeDisplay(curr, total) {
        elTimeCurrent.textContent = formatTime(curr);
        elTimeDuration.textContent = formatTime(total);
        if (total > 0 && document.activeElement !== elSeekBar) {
            elSeekBar.value = Math.round((curr / total) * 1000);
        }
    }

    function updatePlayButtonUI() {
        elPlayBtn.classList.toggle("is-playing", state.isPlaying);
        elPlayIcon.textContent = state.isPlaying ? "❚❚" : "▶";
        elPlayLabel.textContent = state.isPlaying ? "PAUSE SPEECH" : "PLAY SPEECH";
    }

    // Build custom vector SVG knob matching CustomLookAndFeel.h
    function renderKnobSvg(dialEl, value0to100, isDragging) {
        const norm = Math.max(0, Math.min(1, value0to100 / 100));
        const startDeg = -135;
        const endDeg = 135;
        const angleDeg = startDeg + norm * (endDeg - startDeg);
        const cx = 44, cy = 44;

        const polar = (r, deg) => {
            const rad = ((deg - 90) * Math.PI) / 180;
            return [cx + r * Math.cos(rad), cy + r * Math.sin(rad)];
        };

        const arcPath = (r, a1, a2) => {
            const [x1, y1] = polar(r, a1);
            const [x2, y2] = polar(r, a2);
            const large = Math.abs(a2 - a1) > 180 ? 1 : 0;
            return `M ${x1.toFixed(2)} ${y1.toFixed(2)} A ${r} ${r} 0 ${large} 1 ${x2.toFixed(2)} ${y2.toFixed(2)}`;
        };

        // 11 graduation ticks
        let ticksSvg = "";
        for (let i = 0; i < 11; i++) {
            const tNorm = i / 10;
            const deg = startDeg + tNorm * (endDeg - startDeg);
            const major = i === 0 || i === 5 || i === 10;
            const active = tNorm <= norm + 0.005;
            const [ix, iy] = polar(major ? 36.5 : 37.8, deg);
            const [ox, oy] = polar(42.2, deg);
            const col = active ? (major ? "#e07a3f" : "rgba(224,122,63,0.68)") : (major ? "#3b3f4a" : "#26282e");
            ticksSvg += `<line x1="${ix.toFixed(1)}" y1="${iy.toFixed(1)}" x2="${ox.toFixed(1)}" y2="${oy.toFixed(1)}" stroke="${col}" stroke-width="${major ? 1.4 : 1.0}" />`;
        }

        const bgArc = arcPath(33.5, startDeg, endDeg);
        const valArc = norm > 0.004 ? `<path d="${arcPath(33.5, startDeg, angleDeg)}" fill="none" stroke="#e07a3f" stroke-width="2.2" />` : "";
        const [px1, py1] = polar(8.5, angleDeg);
        const [px2, py2] = polar(24.8, angleDeg);
        const rimCol = isDragging ? "rgba(224,122,63,0.8)" : "#2f323b";
        const ptrCol = isDragging ? "#e07a3f" : "#eaecef";

        dialEl.innerHTML = `
            <svg viewBox="0 0 88 88" width="88" height="88" aria-hidden="true">
                ${ticksSvg}
                <path d="${bgArc}" fill="none" stroke="#26282e" stroke-width="2.1" />
                ${valArc}
                <circle cx="${cx}" cy="${cy}" r="28.2" fill="#090a0c" />
                <circle cx="${cx}" cy="${cy}" r="26.5" fill="${isDragging ? "#23262c" : "#1c1e22"}" stroke="${rimCol}" stroke-width="1" />
                <circle cx="${cx}" cy="${cy}" r="19.5" fill="none" stroke="rgba(18,19,22,0.58)" stroke-width="0.9" />
                <line x1="${px1.toFixed(2)}" y1="${py1.toFixed(2)}" x2="${px2.toFixed(2)}" y2="${py2.toFixed(2)}" stroke="${ptrCol}" stroke-width="2.1" stroke-linecap="square" />
            </svg>
        `;
    }

    function updateAllKnobUIs() {
        knobCells.forEach((cell) => {
            const param = cell.dataset.param;
            const val = Math.round(state[param]);
            const dial = cell.querySelector(".knob-dial");
            const readout = cell.querySelector(".knob-readout");
            const dragging = cell.classList.contains("is-dragging");
            renderKnobSvg(dial, val, dragging);
            dial.setAttribute("aria-valuenow", String(val));
            readout.textContent = `${val}%`;
        });
    }

    function updateDeviceButtonsUI() {
        elDeviceButtons.forEach((btn) => {
            const idx = Number(btn.dataset.device);
            btn.classList.toggle("is-active", idx === state.device);
        });
    }

    function updateTextureButtonsUI() {
        elDeviceButtons.forEach((btn) => {
        btn.addEventListener("click", () => {
            const idx = Number(btn.dataset.device);
            if (idx === state.device) return;
            state.device = idx;
            updateDeviceButtonsUI();
            applyDspParameters();
        });
    });

    elTexButtons.forEach((btn) => {
            const idx = Number(btn.dataset.texture);
            btn.classList.toggle("is-selected", idx === state.textureType);
        });
    }

    function updatePresetSelectionUI() {
        elPresetSelect.value = String(state.presetIndex);
        document.querySelectorAll(".preset-pill-btn").forEach((btn, idx) => {
            btn.classList.toggle("is-active", idx === state.presetIndex);
            btn.setAttribute("aria-selected", idx === state.presetIndex ? "true" : "false");
        });
    }

    function loadPreset(index, autoPlayIfRequested = false) {
        const idx = ((index % PRESETS.length) + PRESETS.length) % PRESETS.length;
        state.presetIndex = idx;
        const p = PRESETS[idx];

        const textureChanged = state.textureType !== p.textureType;
        state.device = p.device;
        state.bandwidth = p.bandwidth;
        state.drive = p.drive;
        state.wobble = p.wobble;
        state.texture = p.texture;
        state.textureType = p.textureType;
        state.space = p.space;
        state.duck = p.duck;
        state.mix = p.mix;
        state.bypass = false;

        elBypassBtn.classList.remove("is-bypassed");
        elBypassBtn.setAttribute("aria-pressed", "false");

        updatePresetSelectionUI();
        updateDeviceButtonsUI();
        updateTextureButtonsUI();
        updateAllKnobUIs();

        if (textureChanged && audioCtx && nodes) {
            startTextureLoop(state.textureType);
        }
        applyDspParameters();

        if (state.isPlaying) {
            setAudioStatus(`PLAYING · ${p.name.toUpperCase()}`);
        } else if (autoPlayIfRequested) {
            startPlayback();
        }
    }

    // Populate Preset Dropdown, Quick Strip, and Showcase Cards
    function initPresetsUI() {
        PRESETS.forEach((p, idx) => {
            const num = `0${idx + 1}`;

            const opt = document.createElement("option");
            opt.value = String(idx);
            opt.textContent = `${num}  ${p.name}`;
            elPresetSelect.appendChild(opt);

            const pill = document.createElement("button");
            pill.type = "button";
            pill.className = "preset-pill-btn";
            pill.setAttribute("role", "tab");
            pill.innerHTML = `<span class="preset-pill-num">${num}</span><span>${p.name}</span>`;
            pill.addEventListener("click", () => loadPreset(idx, false));
            elPresetStrip.appendChild(pill);
        });
    }

    // Bind interactive knob dragging, scroll wheel, keyboard, double-click reset
    function initKnobInteractions() {
        knobCells.forEach((cell) => {
            const param = cell.dataset.param;
            const dial = cell.querySelector(".knob-dial");

            let startY = 0;
            let startVal = 0;

            const setParamVal = (next) => {
                state[param] = Math.max(0, Math.min(100, Math.round(next)));
                updateAllKnobUIs();
                applyDspParameters();
            };

            dial.addEventListener("pointerdown", (e) => {
                e.preventDefault();
                dial.setPointerCapture(e.pointerId);
                cell.classList.add("is-dragging");
                startY = e.clientY;
                startVal = state[param];
                renderKnobSvg(dial, state[param], true);
            });

            dial.addEventListener("pointermove", (e) => {
                if (!cell.classList.contains("is-dragging")) return;
                const dy = startY - e.clientY;
                const sensitivity = e.shiftKey ? 0.25 : 0.72;
                setParamVal(startVal + dy * sensitivity);
            });

            const endDrag = () => {
                if (!cell.classList.contains("is-dragging")) return;
                cell.classList.remove("is-dragging");
                renderKnobSvg(dial, state[param], false);
            };

            dial.addEventListener("pointerup", endDrag);
            dial.addEventListener("pointercancel", endDrag);

            dial.addEventListener("wheel", (e) => {
                e.preventDefault();
                const step = e.deltaY < 0 ? 3 : -3;
                setParamVal(state[param] + step);
            }, { passive: false });

            dial.addEventListener("dblclick", () => {
                setParamVal(PRESETS[state.presetIndex][param]);
            });

            dial.addEventListener("keydown", (e) => {
                if (e.key === "ArrowUp" || e.key === "ArrowRight") {
                    e.preventDefault();
                    setParamVal(state[param] + 2);
                } else if (e.key === "ArrowDown" || e.key === "ArrowLeft") {
                    e.preventDefault();
                    setParamVal(state[param] - 2);
                }
            });
        });
    }

    // Live Canvas MoodVisualizer (matches C++ Source/MoodVisualizer.h)
    const HISTORY_LEN = 96;
    const historySig = new Float32Array(HISTORY_LEN);
    const historyTex = new Float32Array(HISTORY_LEN);
    let historyHead = 0;
    let smoothSig = 0;
    let smoothTex = 0;
    let smoothDuck = 0;
    const tmpOutBuf = new Uint8Array(128);
    const tmpTexBuf = new Uint8Array(128);
    const tmpDryBuf = new Uint8Array(128);

    function measurePeak(analyser, buf) {
        if (!analyser) return 0;
        analyser.getByteTimeDomainData(buf);
        let peak = 0;
        for (let i = 0; i < buf.length; i++) {
            const v = Math.abs((buf[i] - 128) / 128);
            if (v > peak) peak = v;
        }
        return peak;
    }

    function drawMoodVisualizer() {
        const ctx = elCanvas.getContext("2d");
        const rect = elCanvas.getBoundingClientRect();
        const dpr = Math.min(window.devicePixelRatio || 1, 2);
        const w = Math.max(300, Math.floor(rect.width));
        const h = Math.max(180, Math.floor(rect.height));

        if (elCanvas.width !== Math.floor(w * dpr) || elCanvas.height !== Math.floor(h * dpr)) {
            elCanvas.width = Math.floor(w * dpr);
            elCanvas.height = Math.floor(h * dpr);
        }

        ctx.save();
        ctx.scale(dpr, dpr);

        // Background
        ctx.fillStyle = "#0b0c0f";
        ctx.fillRect(0, 0, w, h);

        const padL = 16, padR = 16, padT = 26, padB = 24;
        const plotX = padL;
        const plotY = padT;
        const plotW = w - padL - padR;
        const plotH = h - padT - padB;

        const minFreq = 20, maxFreq = 20000;
        const minDb = -24, maxDb = 12;

        const freqToX = (hz) => plotX + (Math.log(hz / minFreq) / Math.log(maxFreq / minFreq)) * plotW;
        const dbToY = (db) => {
            const clamped = Math.max(minDb, Math.min(maxDb, db));
            return plotY + plotH - ((clamped - minDb) / (maxDb - minDb)) * plotH;
        };

        // Technical log-frequency grid
        const gridFreqs = [50, 100, 250, 500, 1000, 2000, 5000, 10000];
        const gridLabels = ["50", "100", "250", "500", "1k", "2k", "5k", "10k"];
        ctx.font = '10px "JetBrains Mono", monospace';
        ctx.textAlign = "center";

        gridFreqs.forEach((f, idx) => {
            const gx = Math.round(freqToX(f)) + 0.5;
            ctx.strokeStyle = "#181a20";
            ctx.lineWidth = 1;
            ctx.beginPath();
            ctx.moveTo(gx, plotY);
            ctx.lineTo(gx, plotY + plotH);
            ctx.stroke();

            ctx.fillStyle = "rgba(132, 138, 150, 0.72)";
            ctx.fillText(gridLabels[idx], gx, plotY + plotH + 14);
        });

        // Horizontal dB lines
        [6, 0, -6, -12, -18].forEach((db) => {
            const gy = Math.round(dbToY(db)) + 0.5;
            ctx.strokeStyle = db === 0 ? "#26282e" : "#181a20";
            ctx.beginPath();
            ctx.moveTo(plotX, gy);
            ctx.lineTo(plotX + plotW, gy);
            ctx.stroke();
        });

        // Live audio, dry vocal ducking & texture scrolling activity bars
        const rawDry = state.isPlaying && nodes ? measurePeak(nodes.dryAnalyser, tmpDryBuf) : 0;
        const rawOut = state.isPlaying && nodes ? measurePeak(nodes.outAnalyser, tmpOutBuf) : 0;
        const rawTex = state.isPlaying && !state.bypass && nodes ? measurePeak(nodes.textureAnalyser, tmpTexBuf) * 4.5 : 0;

        // Real-time Vocal Ducking on Space & Texture (driven by dry voice envelope!)
        const voicePresence = Math.max(0, Math.min(1, (rawDry - 0.025) * 4.2));
        const targetDuckRed = state.isPlaying && !state.bypass ? voicePresence * (state.duck / 100) : 0;
        smoothDuck = targetDuckRed > smoothDuck ? (smoothDuck + 0.42 * (targetDuckRed - smoothDuck)) : smoothDuck * 0.88;
        if (nodes && audioCtx) {
            const duckGainVal = 1.0 - 0.86 * smoothDuck;
            nodes.duckGainNode.gain.setTargetAtTime(duckGainVal, audioCtx.currentTime, 0.02);
        }

        smoothSig = rawOut > smoothSig ? rawOut : smoothSig * 0.86;
        smoothTex = rawTex > smoothTex ? rawTex : smoothTex * 0.84;

        historySig[historyHead] = Math.min(1, Math.pow(smoothSig, 0.65));
        historyTex[historyHead] = Math.min(1, Math.pow(smoothTex, 0.72));
        historyHead = (historyHead + 1) % HISTORY_LEN;

        // Texture activity LED pulse
        if (elTexLed) {
            const ledAmt = state.isPlaying && !state.bypass ? Math.min(1, smoothTex * 1.8) : 0;
            elTexLed.style.backgroundColor = ledAmt > 0.05 ? `rgba(224, 122, 63, ${0.25 + ledAmt * 0.75})` : "#1c1e22";
            elTexLed.style.boxShadow = ledAmt > 0.12 ? `0 0 8px rgba(224, 122, 63, ${ledAmt * 0.7})` : "none";
        }

        const colW = plotW / HISTORY_LEN;
        const maxBarH = plotH * 0.48;
        for (let i = 0; i < HISTORY_LEN; i++) {
            const idx = (historyHead + i) % HISTORY_LEN;
            const x = plotX + i * colW;
            const bwBar = Math.max(1.4, colW - 1.2);

            const sh = historySig[idx] * maxBarH;
            if (sh > 0.6) {
                ctx.fillStyle = "rgba(234, 236, 239, 0.16)";
                ctx.fillRect(x, plotY + plotH - sh, bwBar, sh);
            }
            const th = historyTex[idx] * maxBarH * 0.82;
            if (th > 0.6 && !state.bypass) {
                ctx.fillStyle = "rgba(224, 122, 63, 0.42)";
                ctx.fillRect(x, plotY + plotH - th, bwBar, th);
            }
        }

        // Bandpass + Speaker-EQ magnitude curve
        const bw01 = state.bandwidth / 100;
        const steps = 160;

        ctx.beginPath();
        for (let i = 0; i <= steps; i++) {
            const t = i / steps;
            const freq = minFreq * Math.pow(maxFreq / minFreq, t);
            const db = state.bypass ? 0 : getMagnitudeDb(freq, bw01);
            const px = plotX + t * plotW;
            const py = dbToY(db);
            if (i === 0) ctx.moveTo(px, py);
            else ctx.lineTo(px, py);
        }

        // Translucent fill under curve
        ctx.save();
        ctx.lineTo(plotX + plotW, plotY + plotH);
        ctx.lineTo(plotX, plotY + plotH);
        ctx.closePath();
        ctx.fillStyle = state.bypass ? "rgba(132,138,150,0.06)" : "rgba(224,122,63,0.11)";
        ctx.fill();
        ctx.restore();

        // Crisp curve stroke
        ctx.strokeStyle = state.bypass ? "#7b808b" : "#e07a3f";
        ctx.lineWidth = 2.0;
        ctx.stroke();

        // Resonant device primary peak node marker
        const c = computeBandwidthCurve(bw01, state.device);
        if (!state.bypass && bw01 > 0.04) {
            const mx = freqToX(c.peak1Hz);
            const my = dbToY(getMagnitudeDb(c.peak1Hz, bw01, state.device));
            ctx.beginPath();
            ctx.arc(mx, my, 4, 0, Math.PI * 2);
            ctx.fillStyle = "#0b0c0f";
            ctx.fill();
            ctx.strokeStyle = "#e07a3f";
            ctx.lineWidth = 1.6;
            ctx.stroke();
        }

        // Top telemetry header inside canvas
        const hpStr = c.hpfHz >= 1000 ? `${(c.hpfHz / 1000).toFixed(1)}k` : `${Math.round(c.hpfHz)}Hz`;
        const lpStr = c.lpfHz >= 1000 ? `${(c.lpfHz / 1000).toFixed(1)}kHz` : `${Math.round(c.lpfHz)}Hz`;

        ctx.font = '10px "JetBrains Mono", monospace';
        ctx.textAlign = "left";
        ctx.fillStyle = "#848a96";
        ctx.fillText(`${c.mono ? "MONO" : "STEREO"} // ${hpStr} - ${lpStr}`, plotX, 17);

        ctx.textAlign = "right";
        ctx.fillStyle = state.bypass ? "#848a96" : "#e07a3f";
        const duckStr = !state.bypass && state.duck > 2 ? `DUCK ${(-18 * smoothDuck).toFixed(1)}dB  //  ` : "";
        const rightMeta = state.bypass
            ? "BYPASSED (DRY SPEECH)"
            : `${duckStr}${TEXTURE_NAMES[state.textureType]} ${state.texture}%${state.isPlaying ? "" : " (GATED)"}`;
        ctx.fillText(rightMeta, plotX + plotW, 17);

        // Plot border
        ctx.strokeStyle = "#26282e";
        ctx.lineWidth = 1;
        ctx.strokeRect(plotX + 0.5, plotY + 0.5, plotW - 1, plotH - 1);

        ctx.restore();

        // Sync scrubber timer
        if (state.isPlaying && state.duration > 0) {
            updateTimeDisplay(getCurrentPlaybackTime(), state.duration);
        }

        requestAnimationFrame(drawMoodVisualizer);
    }

    // =========================================================================
    // 6. Storefront Checkout Config ($9 One-Time) + Scroll Motion
    // =========================================================================
    function applyStorefrontConfig() {
        document.querySelectorAll(".js-demo-title").forEach((el) => {
            if (CFG.demoTrackTitle) el.textContent = CFG.demoTrackTitle;
        });

        document.querySelectorAll(".js-buy-cta").forEach((btn) => {
            btn.addEventListener("click", (e) => {
                e.preventDefault();
                const url = (CFG.checkoutUrl || "").trim();
                if (url) {
                    window.location.href = url;
                }
            });
        });
    }

    function initScrollAnimations() {
        const reducedMotion = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;

        // 1. Staggered reveal on scroll
        const reveals = document.querySelectorAll(".reveal");
        if (reducedMotion || !("IntersectionObserver" in window)) {
            reveals.forEach((el) => el.classList.add("is-visible"));
        } else {
            const io = new IntersectionObserver((entries) => {
                entries.forEach((entry) => {
                    if (entry.isIntersecting) {
                        entry.target.classList.add("is-visible");
                        io.unobserve(entry.target);
                    }
                });
            }, { threshold: 0.12, rootMargin: "0px 0px -40px 0px" });

            reveals.forEach((el) => io.observe(el));
        }

        // 2. Top scroll progress bar + subtle 3D perspective straighten on VM-01 rack
        const progressEl = document.getElementById("scrollProgress");
        const rackEl = document.getElementById("vmRack");

        const onScroll = () => {
            const scrollTop = window.scrollY || document.documentElement.scrollTop;
            const docHeight = document.documentElement.scrollHeight - window.innerHeight;
            if (progressEl && docHeight > 0) {
                progressEl.style.width = `${Math.min(100, (scrollTop / docHeight) * 100)}%`;
            }

            if (rackEl && !reducedMotion && window.innerWidth > 760) {
                const rect = rackEl.getBoundingClientRect();
                const vh = window.innerHeight;
                // Progress goes 0 (entering from bottom) -> 1 (comfortably in viewport)
                const enterProgress = Math.max(0, Math.min(1, (vh - rect.top) / (vh * 0.62)));
                const eased = 1 - Math.pow(1 - enterProgress, 3);
                const tiltDeg = (1 - eased) * 7.5;
                const scaleVal = 0.965 + eased * 0.035;
                const shiftY = (1 - eased) * 18;
                rackEl.style.transform = `rotateX(${tiltDeg.toFixed(2)}deg) translateY(${shiftY.toFixed(1)}px) scale(${scaleVal.toFixed(4)})`;
            } else if (rackEl) {
                rackEl.style.transform = "none";
            }
        };

        window.addEventListener("scroll", onScroll, { passive: true });
        window.addEventListener("resize", onScroll, { passive: true });
        onScroll();
    }

    // =========================================================================
    // 7. Event Listeners & Boot
    // =========================================================================
    elPlayBtn.addEventListener("click", () => {
        if (state.isPlaying) pausePlayback();
        else startPlayback();
    });

    elLoopBtn.addEventListener("click", () => {
        state.loop = !state.loop;
        elLoopBtn.classList.toggle("is-active", state.loop);
        elLoopBtn.textContent = state.loop ? "LOOP: ON" : "LOOP: OFF";
        if (speechSource) speechSource.loop = state.loop;
    });

    elSeekBar.addEventListener("input", () => {
        if (state.duration <= 0) return;
        const targetTime = (Number(elSeekBar.value) / 1000) * state.duration;
        state.playbackOffset = targetTime;
        updateTimeDisplay(targetTime, state.duration);
        if (state.isPlaying) startPlayback(targetTime);
    });

    elPresetSelect.addEventListener("change", () => {
        loadPreset(Number(elPresetSelect.value), false);
    });

    elPrevPreset.addEventListener("click", () => loadPreset(state.presetIndex - 1, false));
    elNextPreset.addEventListener("click", () => loadPreset(state.presetIndex + 1, false));

    elBypassBtn.addEventListener("click", () => {
        state.bypass = !state.bypass;
        elBypassBtn.classList.toggle("is-bypassed", state.bypass);
        elBypassBtn.setAttribute("aria-pressed", state.bypass ? "true" : "false");
        applyDspParameters();
    });

    elDeviceButtons.forEach((btn) => {
        btn.addEventListener("click", () => {
            const idx = Number(btn.dataset.device);
            if (idx === state.device) return;
            state.device = idx;
            updateDeviceButtonsUI();
            applyDspParameters();
        });
    });

    elTexButtons.forEach((btn) => {
        btn.addEventListener("click", () => {
            const idx = Number(btn.dataset.texture);
            if (idx === state.textureType) return;
            state.textureType = idx;
            updateTextureButtonsUI();
            if (audioCtx && nodes) startTextureLoop(idx);
            applyDspParameters();
        });
    });

    // Spacebar toggles speech preview when not typing in an input
    window.addEventListener("keydown", (e) => {
        if (e.code === "Space" && !["INPUT", "SELECT", "TEXTAREA", "BUTTON"].includes(document.activeElement.tagName)) {
            e.preventDefault();
            if (state.isPlaying) pausePlayback();
            else startPlayback();
        }
    });

    // Boot
    applyStorefrontConfig();
    initScrollAnimations();
    initPresetsUI();
    initKnobInteractions();
    loadPreset(0, false);
    requestAnimationFrame(drawMoodVisualizer);
})();
