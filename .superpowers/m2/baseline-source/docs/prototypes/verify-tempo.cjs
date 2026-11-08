// Run the actual TAP button handler with a deterministic clock.
const fs=require('node:fs'),assert=require('node:assert/strict');
const html=fs.readFileSync(`${__dirname}/bessel-playground.html`,'utf8');
const handler=html.split("$('#tap').onclick=()=>{")[1].split("};$('#bpm').onchange")[0];
let now=0;const bpm={value:96};const tap=new Function('performance','$','tell','let tapTimes=[];return ()=>{'+handler+'}')({now:()=>now},()=>bpm,()=>{});
tap();now=500;tap();assert.equal(bpm.value,120);now=1000;tap();assert.equal(bpm.value,120);now=5000;tap();assert.equal(bpm.value,120,'long pause starts a new tap sequence');now=5020;tap();assert.equal(bpm.value,300,'limit tempo to supported maximum');
console.log('PASS: actual TAP handler 500ms=120 BPM, multi-tap averaging, pause reset, maximum clamp');
