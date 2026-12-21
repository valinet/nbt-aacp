const assert=require('node:assert/strict')
const {relation}=require('node:vm').runInNewContext(require('node:fs').readFileSync('assets/versions.js','utf8')+'\n;({relation})')
const slots={a:{version:'2026.12.20.10-abc+CLEAN'},b:{version:'2026.12.14.48'}}
for(const [version,result] of Object.entries({
  '2026.12.14':'older','2026.12.20.10':'a','2026.12.14.48.0':'b',
  '2026.12.20.9':'between','2026.12.20.11':'newer','nightly':'unknown'
}))assert.equal(relation(version,slots),result)
console.log('Release comparisons passed')
