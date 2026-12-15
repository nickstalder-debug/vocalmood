const fs = require("fs");
const path = require("path");
const { onRequest } = require("firebase-functions/v2/https");
const { defineSecret } = require("firebase-functions/params");
const admin = require("firebase-admin");

if (!admin.apps.length) {
    admin.initializeApp();
}

const STRIPE_SECRET_KEY = defineSecret("STRIPE_SECRET_KEY");
const CONTACT_TARGET_EMAIL = "yopikk@yahoo.com";

const DOWNLOAD_FILES = {
    win: {
        file: path.join(__dirname, "protected_downloads", "VocalMood_v1.1_Windows.zip"),
        downloadName: "VocalMood_VM01_v1.1_Windows.zip",
        label: "Windows 64-bit (VST3 + Standalone)"
    },
    mac: {
        file: path.join(__dirname, "protected_downloads", "VocalMood_v1.1_macOS.zip"),
        downloadName: "VocalMood_VM01_v1.1_macOS.zip",
        label: "macOS Universal (VST3 + AU + App)"
    }
};

function isValidSessionIdFormat(sessionId) {
    return typeof sessionId === "string" && /^cs_(live|test)_[a-zA-Z0-9_]{16,120}$/.test(sessionId);
}

/**
 * Verifies a Stripe Checkout Session directly against the Stripe REST API.
 * Returns { paid: boolean, email?: string, amountTotal?: number, currency?: string, error?: string }
 */
async function verifyStripeSession(sessionId, rawSecretKey) {
    const secretKey = String(rawSecretKey || "").trim();
    if (!isValidSessionIdFormat(sessionId)) {
        return { paid: false, status: 400, error: "Invalid checkout session ID format." };
    }

    if (!secretKey || (!secretKey.startsWith("sk_") && !secretKey.startsWith("rk_"))) {
        return { paid: false, status: 503, error: "Payment verification is not yet configured on the server." };
    }

    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 9000);

    try {
        const resp = await fetch(`https://api.stripe.com/v1/checkout/sessions/${encodeURIComponent(sessionId)}`, {
            method: "GET",
            headers: {
                Authorization: `Bearer ${secretKey}`,
                Accept: "application/json"
            },
            signal: controller.signal
        });

        if (!resp.ok) {
            return { paid: false, status: 403, error: "Checkout session could not be verified with Stripe." };
        }

        const session = await resp.json();
        const isPaid = session.payment_status === "paid" || session.payment_status === "no_payment_required";

        if (!isPaid) {
            return { paid: false, status: 402, error: "Payment has not been completed for this session." };
        }

        return {
            paid: true,
            status: 200,
            email: session.customer_details?.email || session.customer_email || "",
            amountTotal: session.amount_total || 900,
            currency: (session.currency || "usd").toUpperCase()
        };
    } catch (err) {
        return { paid: false, status: 502, error: "Temporary error contacting Stripe. Please retry." };
    } finally {
        clearTimeout(timer);
    }
}

/**
 * GET /api/verify-session?session_id=cs_...
 * Validates paid Stripe session and returns protected download metadata.
 */
exports.verifySession = onRequest(
    { region: "europe-west1", secrets: [STRIPE_SECRET_KEY], cors: true },
    async (req, res) => {
        res.set("Cache-Control", "no-store");
        const sessionId = String(req.query.session_id || "").trim();

        const check = await verifyStripeSession(sessionId, STRIPE_SECRET_KEY.value());
        if (!check.paid) {
            res.status(check.status || 403).json({ ok: false, error: check.error });
            return;
        }

        const winSizeMb = fs.existsSync(DOWNLOAD_FILES.win.file)
            ? (fs.statSync(DOWNLOAD_FILES.win.file).size / (1024 * 1024)).toFixed(1)
            : "5.2";
        const macSizeMb = fs.existsSync(DOWNLOAD_FILES.mac.file)
            ? (fs.statSync(DOWNLOAD_FILES.mac.file).size / (1024 * 1024)).toFixed(1)
            : "10.5";

        res.status(200).json({
            ok: true,
            email: check.email,
            downloads: {
                win: {
                    url: `/api/download?session_id=${encodeURIComponent(sessionId)}&platform=win`,
                    sizeMb: winSizeMb
                },
                mac: {
                    url: `/api/download?session_id=${encodeURIComponent(sessionId)}&platform=mac`,
                    sizeMb: macSizeMb
                }
            }
        });
    }
);

/**
 * GET /api/download?session_id=cs_...&platform=win|mac
 * Re-verifies paid Stripe session and streams protected ZIP attachment.
 */
exports.downloadPlugin = onRequest(
    { region: "europe-west1", secrets: [STRIPE_SECRET_KEY], cors: false },
    async (req, res) => {
        res.set("Cache-Control", "no-store");
        const sessionId = String(req.query.session_id || "").trim();
        const platform = String(req.query.platform || "").toLowerCase();

        const target = DOWNLOAD_FILES[platform];
        if (!target) {
            res.status(400).send("Invalid platform. Use platform=win or platform=mac.");
            return;
        }

        const check = await verifyStripeSession(sessionId, STRIPE_SECRET_KEY.value());
        if (!check.paid) {
            res.status(check.status || 403).send(check.error || "Payment required.");
            return;
        }

        if (!fs.existsSync(target.file)) {
            res.status(404).send("Release archive not found on server.");
            return;
        }

        const stat = fs.statSync(target.file);
        res.setHeader("Content-Type", "application/zip");
        res.setHeader("Content-Length", String(stat.size));
        res.setHeader("Content-Disposition", `attachment; filename="${target.downloadName}"`);
        fs.createReadStream(target.file).pipe(res);
    }
);

/**
 * POST /api/contact
 * Validates contact form submission, persists backup in RTDB, and forwards email to yopikk@yahoo.com.
 */
exports.submitContact = onRequest(
    { region: "europe-west1", cors: true },
    async (req, res) => {
        if (req.method !== "POST") {
            res.status(405).json({ ok: false, error: "Method not allowed." });
            return;
        }

        const body = req.body || {};
        const name = String(body.name || "").trim().slice(0, 120);
        const email = String(body.email || "").trim().slice(0, 160);
        const topic = String(body.topic || "General Inquiry").trim().slice(0, 100);
        const message = String(body.message || "").trim().slice(0, 4000);

        if (!name || !/^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/.test(email) || message.length < 3) {
            res.status(400).json({ ok: false, error: "Please enter a valid name, email address, and message." });
            return;
        }

        let savedToDb = false;
        let sentEmail = false;

        try {
            await admin.database().ref("contactMessages").push({
                name,
                email,
                topic,
                message,
                createdAt: Date.now()
            });
            savedToDb = true;
        } catch (_) {}

        const controller = new AbortController();
        const timer = setTimeout(() => controller.abort(), 7000);
        try {
            const formResp = await fetch(`https://formsubmit.co/ajax/${encodeURIComponent(CONTACT_TARGET_EMAIL)}`, {
                method: "POST",
                headers: {
                    "Content-Type": "application/json",
                    Accept: "application/json",
                    Origin: "https://vocalmood-vm01.web.app",
                    Referer: "https://vocalmood-vm01.web.app/contact.html"
                },
                body: JSON.stringify({
                    name,
                    email,
                    _replyto: email,
                    _subject: `[VocalMood] ${topic} — ${name}`,
                    topic,
                    message
                }),
                signal: controller.signal
            });
            if (formResp.ok) sentEmail = true;
        } catch (_) {
        } finally {
            clearTimeout(timer);
        }

        if (sentEmail || savedToDb) {
            res.status(200).json({ ok: true, emailed: sentEmail, archived: savedToDb });
        } else {
            res.status(502).json({ ok: false, error: `Could not deliver message. Please email ${CONTACT_TARGET_EMAIL} directly.` });
        }
    }
);
