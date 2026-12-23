stop(); var o = {}; o.watch("w", function (p, x, y) { this.w = y + 1; return y; }); o.w = 1; trace("w " + o.w); trace("end");
