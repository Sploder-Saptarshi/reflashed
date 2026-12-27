Reflashed: play Flash files on your own computer or website
===========================================================

Starting it
-----------
In the unzipped folder, run

    python3 serve.py 8080

and open http://localhost:8080/viewer.html to play a .swf file: pick one,
drop one on the page, or add ?swf=ADDRESS to load one from the web (the other
site has to allow it with CORS). http://localhost:8080/embed.html shows Flash
movies embedded in a page.

Opening the .html files directly doesn't work: they need a web server.
serve.py needs nothing but Python 3. Any other web server will do as well, if
it sends .wasm files as application/wasm. It may also send the smaller .br
files in their place, with "Content-Encoding: br", as serve.py does. The first
visit then downloads about 3 MB instead of 14.

Using it on your website
------------------------
Copy the files to your server and add this to a page:

    <script src="reflashed.js"></script>

Every <object> and <embed> with a Flash movie then plays in Reflashed, also
those that a script such as swfobject adds later. To change options, set them
before that line:

    <script>
      window.Reflashed = { config: { autoplay: 'on', storage: 'ask' } };
    </script>

docs/API.md in the project's repository has all options and methods.

Browsers
--------
Chrome and Edge 95, Firefox 100, Safari 16.4, or newer. Older ones show a
message that says so.

There are three copies of the player, and the script picks the right one:

    reflashed.wasm      current browsers
    reflashed_nt.wasm   Chrome before 112, Firefox before 121, and Safari
    reflashed_mt.wasm   pages that are cross-origin isolated; it draws with
                        several processors

What to know
------------
- The camera and the microphone need https or localhost.
- Sockets and RTMP need a WebSocket proxy (option socketProxy).
- ActionScript Workers need Chrome or Edge 137, or Firefox 153.
- Video with DRM doesn't play.
- Add ?jit=0 to the viewer's address to run ActionScript 3 without the
  compiler, which helps to find bugs.

Credits
-------
The player is Adobe AIR 32's runtime, converted to WebAssembly, with
ActionScript 1 and 2 from Flash Player 35. H.264, AAC and MP3 are decoded by
FFmpeg n7.1.1 (LGPL 2.1, https://ffmpeg.org), changed by
native/codecs/ffmpeg.patch in the project's repository.
