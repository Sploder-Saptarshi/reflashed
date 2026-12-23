stop(); var a = {n:1}; var b = {m:2}; a.__proto__ = b; b.__proto__ = a; for (var k in a) trace("k " + k); trace("end");
