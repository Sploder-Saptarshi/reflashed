window.Reflashed = {
  config: {
    // ---- Taking over the page
    polyfills: true, // play <object> and <embed> movies
    favorFlash: true, // do nothing if real Flash is installed
    spoofPlugin: true, // tell scripts that Flash is installed
    publicPath: null, // folder of js/ and assets/; null: the script's

    // ---- Starting and appearance
    autoplay: 'auto', // 'on', 'off' (click first) or 'auto' (if sound can)
    showLoading: true, // show the loading screen
    volume: 1, // 0 to 1
    contextMenu: true, // Flash's right-click menu
    letterbox: 'off', // 'on': black bars around the stage
    forceScale: false, // the movie can't change your scale
    forceAlign: false, // the movie can't change your salign
    frameRate: null, // frames a second; null: the movie's
    windowColor: null, // '#rrggbb' for the player's windows
    fonts: null, // { 'Arial': '/arial.ttf' }, also _sans, _serif
    globalSettings: null, // function to open instead of Global Settings

    // ---- What a movie may do
    storage: 'ask', // saving: 'ask', 'allow', 'deny', bytes or a function
    store: 'local', // saved in: 'local', 'session', 'none' or a Storage
    camera: 'ask', // and microphone: 'ask', 'allow', 'deny' or a function
    openUrl: 'allow', // links: 'allow', 'confirm', 'deny' or a function
    scriptStuck: 'ask', // slow AS1/2: 'ask', 'stop', 'continue', function
    scriptSeconds: null, // stop slow AS1/2 after this long, without asking

    // ---- Network
    baseUrl: null, // start of relative addresses; null: the page
    urlRewrites: null, // [['http://old.example/', '/new/']] or a function
    showRewrites: false, // the movie sees the rewritten addresses
    upgradeToHttps: true, // load http: as https: on https: pages
    socketProxy: null, // 'wss://...' proxy, needed for sockets and RTMP

    // ---- The player itself
    playerVersion: null, // version movies see; null: 32
    workers: true, // ActionScript Workers
    hwVideo: true, // hardware H.264 decoding
    jit: null, // fast ActionScript 3; on unless false
    wheel: null, // 'page': the mouse wheel also scrolls the page
    gamepad: null, // buttons as key codes: { south: 32 }
    trace: false, // trace() as reflashed-trace events
    verbose: false, // log to the console

    // ---- Uncomment to use
    // fetch: (url, init) => fetch(url, init), // makes the movie's requests
    // pageUrl: 'https://example.com/', // page address the movie is told

    // ---- HTML parameters, for tags that don't have them
    // flashVars: { level: 3 }, // variables for the movie
    // allowScriptAccess: 'sameDomain', // or 'always', 'never'
    // allowNetworking: 'all', // or 'internal', 'none'
    // allowFullScreen: 'false', // 'true': allow full screen
    // allowFullScreenInteractive: 'false', // 'true': with typing
    // scale: 'showAll', // or 'noBorder', 'exactFit', 'noScale'
    // salign: '', // edge to align to: 'T', 'L', 'TL'...
    // wmode: 'window', // or 'opaque', 'transparent'
    // quality: 'high', // or 'low', 'medium', 'best'
    // bgcolor: '#000000', // replaces the movie's background
    // base: '.', // relative addresses start at the movie
    // menu: 'true', // 'false': shorter right-click menu
    // play: 'true', // 'false': start paused
    // loop: 'true', // 'false': stop at the last frame
  },
};
