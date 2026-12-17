// Build the very same rules used by solo play. Run before deploying the function.
import {readFileSync,writeFileSync} from 'node:fs'
const html=readFileSync(new URL('../../../web-portal/src/assets/games/moonshine-trail.html',import.meta.url),'utf8')
const rules=html.split('<script>')[1].split('function scene(')[0]
if(!rules.includes('function familyChoice')||rules.includes('</script>'))throw Error('Check game bundle boundaries')
writeFileSync(new URL('engine.mjs',import.meta.url),rules+'\nexport {fresh,configure,restoreLinks,view,act,regions}\n')
