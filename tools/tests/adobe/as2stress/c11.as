stop(); function rec(n) { m = n; return rec(n + 1); } onEnterFrame = function () { trace("m " + m); }; trace("rec " + rec(0)); trace("end");
