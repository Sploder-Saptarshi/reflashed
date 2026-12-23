// page-side helpers for eitest.swf / lctest.swf (pptest.js INIT=tools/tests/eitest_init.js)
window.eiLog = [];
window.eiTest = function (x) {
  return x;
};
window.eiSum = function (a, b, c) {
  return a + b + c;
};
window.eiNoReturn = function () {};
window.eiThrow = function () {
  throw new Error('thrown from page');
};
window.eiNs = {
  deep: function (x) {
    return x * 10;
  },
};
window.eiReport = function (m) {
  window.eiLog.push(m);
  console.log('EIREPORT ' + m);
};
window.eiReady = function () {
  window.eiReadyFlag = true;
  console.log('EIREPORT ready');
};
