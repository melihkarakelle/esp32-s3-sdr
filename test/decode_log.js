// node test/decode_log.js <packet log> <out prefix>  -> <prefix>.<apid>.gray (1568 wide) per channel
const fs = require('fs'), { LrptImage } = require('../web/lrptimg.js');
const img = new LrptImage(), data = fs.readFileSync(process.argv[2]);
for (let i = 0; i < data.length; i += 5000) img.feed(new Uint8Array(data.subarray(i, i + 5000)));   // fed in pieces, as the page does
console.log('packets', img.packets, 'height', img.height, 'channels', Object.keys(img.channels).join(','));
for (const a in img.channels) fs.writeFileSync(process.argv[3] + '.' + a + '.gray', img.plane(+a));
