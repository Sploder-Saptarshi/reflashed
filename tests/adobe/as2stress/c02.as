stop(); function F() { super(); this.i = 1; } F.prototype.__proto__ = F.prototype; var f = new F(); trace("F " + f.i); trace(f instanceof F); trace(f instanceof Array); trace("end");
