// movie: swf=11.8 size=320:240 fps=30
import flash.xml.*;

class Main {
  static function main() {
    T.start();
    T.guard(function() {
      var x = new XML('<a xmlns:n="urn:n"><b id="1">t1</b><b id="2" k="v"><c>deep</c></b><n:d>ns</n:d><!-- c --><![CDATA[raw<>]]></a>');
      T.check(x.child("b").length() == 2, 1);
      T.check(x.descendants("c").toString() == "deep", 2);
      T.check(x.child("b")[1].attribute("k").toString() == "v", 3);
      T.check(x.elements().length() >= 3, 4);
      T.check(x.toXMLString().indexOf("<b id=\"1\">t1</b>") > 0, 5);
      x.appendChild(new XML("<e>new</e>"));
      T.check(x.child("e").length() == 1, 6);
      x.child("b")[0].setLocalName("bb");
      T.check(x.child("bb").length() == 1, 7);
      T.check(x.nodeKind() == "element" && x.inScopeNamespaces().length >= 1, 8);
      var d = new XMLDocument();
      d.ignoreWhite = true;
      d.parseXML("<r><i a='1'/><i a='2'/></r>");
      T.check(d.firstChild.childNodes.length == 2, 9);
      var o = haxe.Json.parse('{"a":[1,2,{"b":null}],"s":"x\\u00e9\\n","n":-1.5e2,"t":true}');
      T.check(o.a[2].b == null && o.n == -150 && o.t == true && o.s.length == 3, 10);
      var s = haxe.Json.stringify({z: 1, a: ([1, "two", false] : Array<Dynamic>), n: null});
      T.check(s.indexOf("\"a\":[1,\"two\",false]") > 0, 11);
      var jj:Dynamic = untyped __global__["JSON"];
      var r = jj.parse("[1,2,3]");
      T.check(r.length == 3 && jj.stringify(r) == "[1,2,3]", 12);
      T.pass();
    });
  }
}
