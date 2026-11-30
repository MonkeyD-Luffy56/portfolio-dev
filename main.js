// edit this list to add or update code projects
const projects = [
  {
    name: 'StudyTrack',
    tag: 'MERN · Auth · Admin dashboard',
    desc: 'Exam planner where you add exams and topics, tick them off and track progress. JWT login and a role-based admin panel with usage stats.',
    stack: ['React', 'Express', 'MongoDB', 'JWT'],
    live: 'https://studytrack-eta-six.vercel.app',
    code: 'https://github.com/MonkeyD-Luffy56/studytrack',
  },
  {
    name: 'QuickPoll',
    tag: 'MERN · WebSockets',
    desc: 'Create a poll, share the link, watch votes come in live. One vote per person enforced with an atomic MongoDB update, plus timed polls that close themselves.',
    stack: ['React', 'Express', 'MongoDB', 'Socket.io'],
    live: 'https://quickpoll-liart.vercel.app',
    code: 'https://github.com/MonkeyD-Luffy56/quickpoll',
  },
  {
    name: 'Desk Companion',
    tag: 'Arduino · IoT · Work in progress',
    desc: 'A little desk mascot on the Arduino Uno R4 WiFi. Anime-style eyes on the LED matrix react to the light and temperature around it, and the buttons switch it to a Wi-Fi synced clock.',
    stack: ['Arduino', 'C++', 'LED matrix', 'Sensors'],
    note: 'In progress',
  },
];

const reduceMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

// project list
const list = document.getElementById('project-list');
projects.forEach((p, i) => {
  const links = [
    p.live && `<a href="${p.live}" target="_blank" rel="noopener">Live ↗</a>`,
    p.code && `<a href="${p.code}" target="_blank" rel="noopener">Code ↗</a>`,
  ].filter(Boolean);

  list.insertAdjacentHTML(
    'beforeend',
    `<article class="project reveal">
      <span class="project-num">${String(i + 1).padStart(2, '0')}</span>
      <div class="project-body">
        <span class="meta">${p.tag}</span>
        <h3>${p.name}</h3>
        <p>${p.desc}</p>
        <ul class="stack">${p.stack.map((s) => `<li>${s}</li>`).join('')}</ul>
      </div>
      <div class="project-links">${links.length ? links.join('') : `<span class="muted">${p.note || 'Soon'}</span>`}</div>
    </article>`
  );
});

// ticker
const words = ['Posters', 'React', 'Reels', 'Brand sets', 'Node.js', 'Websites', 'Motion', 'Arduino', 'Campaigns', 'MongoDB'];
const ticker = document.getElementById('ticker');
const tickerHtml = words.map((w) => `<span>${w}</span><span class="star">✳</span>`).join('');
ticker.innerHTML = tickerHtml + tickerHtml;

// generative poster in the hero
const palette = ['#d8fb72', '#ff7457', '#a7c7ff', '#f2f0e8', '#ebd7c4', '#c8e3d7', '#e5a3ba'];
const posterWords = [
  ['MAKE', 'noise'],
  ['SHIP', 'it'],
  ['STAY', 'weird'],
  ['CODE', 'loud'],
  ['CUT', 'sharp'],
  ['BOLD', 'moves'],
  ['DREAM', 'big'],
];
const shapesEl = document.getElementById('gen-shapes');
const wordEl = document.getElementById('gen-word');
const numEl = document.getElementById('gen-num');
const posterEl = document.getElementById('gen-poster');
let count = 1;
let lastWord = 0;

const pick = (arr) => arr[Math.floor(Math.random() * arr.length)];
const rand = (min, max) => min + Math.random() * (max - min);

function remix() {
  const bg = pick(palette.slice(3));
  const ink = '#11120f';
  posterEl.style.setProperty('--poster-bg', bg);
  posterEl.style.setProperty('--poster-ink', ink);

  const shapes = [];
  const n = Math.floor(rand(3, 6));
  for (let i = 0; i < n; i++) {
    const kind = pick(['circle', 'half', 'ring', 'bar', 'blob']);
    const size = rand(70, 220);
    const color = pick(palette.filter((c) => c !== bg));
    const x = rand(-10, 75);
    const y = rand(-5, 70);
    const r = rand(-40, 40);
    shapes.push(
      `<span class="shape ${kind}" style="--s:${size}px;--c:${color};left:${x}%;top:${y}%;transform:rotate(${r}deg)"></span>`
    );
  }
  shapesEl.innerHTML = shapes.join('');

  let w;
  do {
    w = Math.floor(Math.random() * posterWords.length);
  } while (w === lastWord && posterWords.length > 1);
  lastWord = w;
  wordEl.innerHTML = `${posterWords[w][0]}<br><i>${posterWords[w][1]}</i>`;
  numEl.textContent = String(count++).padStart(3, '0');

  posterEl.classList.remove('pop');
  void posterEl.offsetWidth;
  posterEl.classList.add('pop');
}

posterEl.addEventListener('click', remix);
remix();
if (!reduceMotion) {
  let auto = setInterval(remix, 4500);
  posterEl.addEventListener('mouseenter', () => clearInterval(auto));
  posterEl.addEventListener('mouseleave', () => (auto = setInterval(remix, 4500)));
}

// tilt the poster a little with the mouse
if (!reduceMotion && window.matchMedia('(pointer: fine)').matches) {
  posterEl.addEventListener('mousemove', (e) => {
    const b = posterEl.getBoundingClientRect();
    const x = (e.clientX - b.left) / b.width - 0.5;
    const y = (e.clientY - b.top) / b.height - 0.5;
    posterEl.style.transform = `rotate(-3deg) rotateY(${x * 10}deg) rotateX(${-y * 10}deg)`;
  });
  posterEl.addEventListener('mouseleave', () => (posterEl.style.transform = ''));
}

// reveal on scroll
const revealEls = document.querySelectorAll('.reveal');
if (reduceMotion || !('IntersectionObserver' in window)) {
  revealEls.forEach((el) => el.classList.add('visible'));
} else {
  const io = new IntersectionObserver(
    (entries) => {
      entries.forEach((en) => {
        if (en.isIntersecting) {
          en.target.classList.add('visible');
          io.unobserve(en.target);
        }
      });
    },
    { threshold: 0.12 }
  );
  revealEls.forEach((el) => io.observe(el));
}

// only show the CV link if the file is there
fetch('Tanmay_Shivsharan_CV.pdf', { method: 'HEAD' })
  .then((r) => {
    if (r.ok && (r.headers.get('content-type') || '').includes('pdf')) {
      document.getElementById('cv-link').hidden = false;
    }
  })
  .catch(() => {});
