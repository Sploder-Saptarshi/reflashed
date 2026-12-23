stop(); var a = {}; a.addProperty("g", function () { return this.g; }, function (v) { this.g = v; }); trace("get " + a.g); a.g = 3; trace("set");
