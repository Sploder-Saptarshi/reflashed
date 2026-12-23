// the child SWF of app_domain.hx: its own Base, with m(), and Sub overriding it
class Base {
  public function new() {}

  public function m() {
    return "base";
  }
}

class Sub extends Base {
  public function new() {
    super();
  }

  override public function m() {
    return "sub";
  }
}

class Child {
  static function main() {
    new Sub();
  }
}
