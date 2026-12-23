stop(); c0 = function () {}; c0.prototype.m = function () { trace("m"); super.m(); }; c0.prototype.__proto__ = c0.prototype; var c = new c0(); c.m(); trace("super done");
