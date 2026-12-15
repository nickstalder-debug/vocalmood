/**
 * VOCAL MOOD // VM-01 — Storefront Configuration
 */
window.VOCALMOOD_CONFIG = {
    productName: "VocalMood VM-01",
    version: "v1.1",
    price: "$9",

    // Stripe Payment Link ($9 one-time payment)
    // In Stripe Dashboard -> Payment Link -> After payment -> Redirect to:
    //   https://vocalmood-vm01.web.app/download.html?session_id={CHECKOUT_SESSION_ID}
    checkoutUrl: "https://buy.stripe.com/cNieVcfHF7fcfyC3XGcjS03",

    // Contact & Socials
    supportEmail: "yopikk@yahoo.com",
    instagramUrl: "https://www.instagram.com/vocalmood_vm/",

    // Existing Firebase Realtime Database URL (used for contactMessages backup; existing subscribers untouched)
    firebaseRtdbUrl: "https://vocalmood-vm01-default-rtdb.europe-west1.firebasedatabase.app",

    // Interactive browser preview source
    demoAudioUrl: "assets/obama-speech.mp3",
    demoTrackTitle: "BARACK OBAMA — VICTORY SPEECH (DRY SOURCE)"
};
