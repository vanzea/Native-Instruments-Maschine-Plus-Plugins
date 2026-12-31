// Writes patterns made by the browser page's own generator, to compare with Gloed's (test_gloed patterns).
//   node gloed_pattern.js <page.html> > patterns.txt
const h = require('fs').readFileSync(process.argv[2], 'utf8'), a = h.indexOf('// ---- pattern generator'), b = h.indexOf('function measure()');
const g = new Function('const BARS=[1,2,3,4,6,8];const S={m:{},hand:false,seed:1,base:[],steps:[]};' + h.slice(a, b) + ';return{S,generate}')();
for (let seed = 1; seed <= 20; seed++) for (let len = 0; len < 6; len++) for (const hits of [1, 3, 5, 8]) for (const sync of [0, .3, .6, 1]) for (const vary of [0, .4, 1]) {
  g.S.hand = false; g.S.seed = seed; g.S.m = { bars: len, hits: hits * [1, 2, 3, 4, 6, 8][len], sync, vary }; g.generate();
  console.log(seed, len, hits, Math.round(sync * 100), Math.round(vary * 100), g.S.steps.map(v => v > .7 ? 'X' : v ? 'o' : '.').join(''));
}
