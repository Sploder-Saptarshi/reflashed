// movie: swf=11.8 size=320:240 fps=30
// A SWF from a web page runs in Flash Player's "remote" sandbox: Security.allowDomain / allowInsecureDomain /
// loadPolicyFile work (AIR's "application" sandbox throws SecurityError #3207), loaderInfo.url is the http
// URL.
import flash.system.Security;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var li = flash.Lib.current.loaderInfo;
      T.log("sandboxType=" + Security.sandboxType + " url=" + li.url + " loaderURL=" + li.loaderURL);
      T.check(Security.sandboxType == "remote", 1);
      var e1 = 0;
      try {
        Security.allowDomain("*");
      } catch (e:Dynamic) {
        e1 = 1;
      }
      T.check(e1 == 0, 2);
      var e2 = 0;
      try {
        Security.allowInsecureDomain("*");
      } catch (e:Dynamic) {
        e2 = 1;
      }
      T.check(e2 == 0, 3);
      var e3 = 0;
      try {
        Security.loadPolicyFile("crossdomain.xml");
      } catch (e:Dynamic) {
        e3 = 1;
      }
      T.check(e3 == 0, 4);
      T.check(li.url.indexOf("http") == 0, 5);
      T.pass();
    });
  }
}
