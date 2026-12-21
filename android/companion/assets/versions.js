'use strict'
// Compare numeric release components only. Build metadata differs across forks.
function compare(version,old) {
  const parts=v=>v?.match(/^v?(\d+(?:\.\d+)*)/)?.[1].split('.')
  const a=parts(version),b=parts(old)
  if(!a||!b)return 'unknown'
  for(let i=0;i<Math.max(a.length,b.length);i++){
    const delta=Number(a[i]||0)-Number(b[i]||0)
    if(delta)return delta>0?'newer':'older'
  }
  return 'same'
}
function relation(version,unit) {
  const ids=['a','b'].filter(id=>unit[id].version)
  const same=ids.find(id=>compare(version,unit[id].version)==='same')
  if(same)return same
  if(ids.every(id=>compare(version,unit[id].version)==='newer'))return 'newer'
  if(ids.every(id=>compare(version,unit[id].version)==='older'))return 'older'
  if(ids.some(id=>compare(version,unit[id].version)==='unknown'))return 'unknown'
  return 'between'
}
