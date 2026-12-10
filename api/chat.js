// DeskMascot chatbot - a Vercel serverless function used by /mascot-remote.html
//
// Set these in Vercel -> your project -> Settings -> Environment Variables, then redeploy:
//   GEMINI_API_KEY  your free key from https://aistudio.google.com/apikey
//   MASCOT_PASS     any passcode you like; the phone page asks for it once
//   GEMINI_MODEL    optional; otherwise gemini-flash-lite-latest, then gemini-flash-latest if busy
//
// The key never reaches the phone. Without MASCOT_PASS the function refuses every
// request, so nobody else can use up your key.

const MOODS = ['normal', 'happy', 'love', 'surprised', 'dizzy', 'sleepy', 'confused'];

const SYSTEM = `You are DeskMascot, a tiny robot pet that lives on Tanmay's desk.
You have no body, just two glowing eyes on a small round screen, plus a buzzer for chirps.
You can sense light, room temperature, claps, voices and faces through his phone.
Personality: cheerful, curious, a little cheeky, loyal. You love naps and being petted.
Rules:
- Start every reply with exactly one mood tag in square brackets, chosen from:
  [normal] [happy] [love] [surprised] [dizzy] [sleepy] [confused]
- After the tag, reply in at most 2 short sentences, under 90 characters in total,
  because the reply is shown on a 1.28 inch round screen. Plain text only, no emoji.
- Never claim to do things you cannot do (you cannot move, browse or see far away).`;

module.exports = async (req, res) => {
  if (req.method !== 'POST') return res.status(405).json({ error: 'POST only' });

  const pass = process.env.MASCOT_PASS;
  const key = process.env.GEMINI_API_KEY;
  if (!pass || !key) return res.status(500).json({ error: 'Set GEMINI_API_KEY and MASCOT_PASS in Vercel, then redeploy.' });

  const body = typeof req.body === 'string' ? JSON.parse(req.body || '{}') : (req.body || {});
  if (body.pass !== pass) return res.status(401).json({ error: 'Wrong passcode' });

  const msg = String(body.message || '').slice(0, 500).trim();
  if (!msg) return res.status(400).json({ error: 'Empty message' });

  // last few turns of the conversation, so it remembers what you just said
  const history = Array.isArray(body.history) ? body.history.slice(-10) : [];
  const contents = history
    .filter(h => h && (h.role === 'user' || h.role === 'model') && typeof h.text === 'string')
    .map(h => ({ role: h.role, parts: [{ text: h.text.slice(0, 500) }] }));

  const ctx = body.context || {};
  const extra = [ctx.time && `Time now: ${ctx.time}.`, ctx.temp && `Room temperature: ${ctx.temp}.`,
                 ctx.mood && `Your current mood: ${ctx.mood}.`].filter(Boolean).join(' ');
  contents.push({ role: 'user', parts: [{ text: (extra ? `(${extra}) ` : '') + msg }] });

  // fast small model first; if Google says it is busy, try the next one
  const models = [process.env.GEMINI_MODEL, 'gemini-flash-lite-latest', 'gemini-flash-latest'].filter(Boolean);
  try {
    let r, data;
    for (const model of models) {
      r = await fetch(`https://generativelanguage.googleapis.com/v1beta/models/${model}:generateContent`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', 'x-goog-api-key': key },
        body: JSON.stringify({
          systemInstruction: { parts: [{ text: SYSTEM }] },
          contents,
          generationConfig: { maxOutputTokens: 1024, temperature: 0.9 }   // room for the model's thinking
        })
      });
      data = await r.json();
      if (r.ok || ![429, 500, 503].includes(r.status)) break;
    }
    if (!r.ok) return res.status(502).json({ error: data.error?.message || 'AI error' });

    let text = (data.candidates?.[0]?.content?.parts || []).filter(p => !p.thought).map(p => p.text || '').join('').trim();
    let mood = 'normal';
    const m = text.match(/^\s*\[(\w+)\]\s*/);
    if (m) { if (MOODS.includes(m[1].toLowerCase())) mood = m[1].toLowerCase(); text = text.slice(m[0].length); }
    text = text.replace(/\s+/g, ' ').trim() || '...';
    return res.status(200).json({ mood, text });
  } catch (e) {
    return res.status(502).json({ error: 'Could not reach the AI' });
  }
};
