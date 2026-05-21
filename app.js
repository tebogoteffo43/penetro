import { initializeApp } from "https://www.gstatic.com/firebasejs/10.12.0/firebase-app.js";
import { getAuth, createUserWithEmailAndPassword, signInWithEmailAndPassword, signOut, onAuthStateChanged }
    from "https://www.gstatic.com/firebasejs/10.12.0/firebase-auth.js";
import { getFirestore, collection, addDoc, setDoc, doc, serverTimestamp }
    from "https://www.gstatic.com/firebasejs/10.12.0/firebase-firestore.js";

const firebaseConfig = {
    apiKey: "AIzaSyD9o7tWrAKbiFNMjYLfh9rJrLA-peYlVvU",
    authDomain: "eee41113f.firebaseapp.com",
    projectId: "eee41113f",
    storageBucket: "eee41113f.firebasestorage.app",
    messagingSenderId: "597851271482",
    appId: "1:597851271482:web:f0c5bd91f29cf206162003"
};

const app  = initializeApp(firebaseConfig);
const auth = getAuth(app);
const db   = getFirestore(app);

// Sign Up — now saves name + surname to Firestore
export async function signUp(email, password, name, surname) {
    const cred = await createUserWithEmailAndPassword(auth, email, password);
    await setDoc(doc(db, "users", cred.user.uid), {
        name,
        surname,
        email,
        createdAt: serverTimestamp()
    });
    return cred;
}

// Sign In
export async function signIn(email, password) {
    return await signInWithEmailAndPassword(auth, email, password);
}

// Sign Out
export async function logOut() {
    return await signOut(auth);
}

// Log a sensor reading to Firestore
export async function logReading(reading) {
    const user = auth.currentUser;
    if (!user) throw new Error("Not logged in");
    await addDoc(collection(db, "users", user.uid, "readings"), {
        ...reading,
        timestamp: serverTimestamp()
    });
}

export { auth, onAuthStateChanged };