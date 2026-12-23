stop(); var s = "x"; for (var i = 0; i < 20; i++) s += s; trace(s.length); trace(s.split("").length); trace(s.indexOf("y")); trace(s.substr(-3, 99)); trace(s.lastIndexOf("x", -1));
