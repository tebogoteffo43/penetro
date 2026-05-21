// ── Firebase ──────────────────────────────────────────────────────────────
import { initializeApp } from "https://www.gstatic.com/firebasejs/10.12.0/firebase-app.js";
import {
    getAuth,
    createUserWithEmailAndPassword,
    signInWithEmailAndPassword,
    signOut,
    onAuthStateChanged
} from "https://www.gstatic.com/firebasejs/10.12.0/firebase-auth.js";
import {
    getFirestore,
    collection,
    addDoc,
    query,
    orderBy,
    serverTimestamp,
    onSnapshot
} from "https://www.gstatic.com/firebasejs/10.12.0/firebase-firestore.js";

// ── Config ────────────────────────────────────────────────────────────────
const firebaseConfig = {
    apiKey:            "AIzaSyD9o7tWrAKbiFNMjYLfh9rJrLA-peYlVvU",
    authDomain:        "eee41113f.firebaseapp.com",
    projectId:         "eee41113f",
    storageBucket:     "eee41113f.firebasestorage.app",
    messagingSenderId: "597851271482",
    appId:             "1:597851271482:web:f0c5bd91f29cf206162003"
};

// ── Init ──────────────────────────────────────────────────────────────────
const app  = initializeApp(firebaseConfig);
const auth = getAuth(app);
const db   = getFirestore(app);

// ── Auth helpers ──────────────────────────────────────────────────────────
export async function signUp(email, password) {
    return await createUserWithEmailAndPassword(auth, email, password);
}

export async function signIn(email, password) {
    return await signInWithEmailAndPassword(auth, email, password);
}

export async function logOut() {
    return await signOut(auth);
}

// ── Firestore: save one reading ───────────────────────────────────────────
// data = { temperature, distance, moisture, weight }
export async function logReading(data) {
    const user = auth.currentUser;
    if (!user) throw new Error("Not authenticated");

    await addDoc(
        collection(db, "users", user.uid, "readings"),
        { ...data, timestamp: serverTimestamp() }
    );
}

// ── Firestore: real-time listener ─────────────────────────────────────────
// callback receives array of { id, temperature, distance, moisture, weight, timestamp (Date) }
// returns unsubscribe function
export function subscribeReadings(callback) {
    const user = auth.currentUser;
    if (!user) throw new Error("Not authenticated");

    const q = query(
        collection(db, "users", user.uid, "readings"),
        orderBy("timestamp", "asc")
    );

    return onSnapshot(q, (snap) => {
        const readings = snap.docs.map(doc => {
            const d = doc.data();
            return {
                id:          doc.id,
                temperature: d.temperature  ?? null,
                distance:    d.distance     ?? null,
                moisture:    d.moisture     ?? null,
                weight:      d.weight       ?? null,
                timestamp:   d.timestamp?.toDate() ?? null
            };
        });
        callback(readings);
    });
}

// ── Re-exports ────────────────────────────────────────────────────────────
export { auth, onAuthStateChanged };