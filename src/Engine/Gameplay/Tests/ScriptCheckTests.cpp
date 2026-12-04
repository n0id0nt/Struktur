#include "Engine/Gameplay/ScriptCheck.h"
#include "doctest.h"

using namespace Struktur::Gameplay;

static bool Mentions(const std::string& found, const char* text)
{
	return found.find(text) != std::string::npos;
}

TEST_CASE("A script that holds no data passes")
{
	CHECK(FindScriptData("") == "");
	// Named first: MSVC mishandles a multi-line raw string inside a macro.
	const char* selector = R"wren(
import "gameplay" for Controller, State

class Selector {
    static select(actor) {
        var isAi = Controller.isAi(actor)
        if (isAi) {
            var power_watts = State.get(actor, "power")
        }
        return isAi ? 2 : 1
    }
}
)wren";
	CHECK(FindScriptData(selector) == "");
}

TEST_CASE("Comments and strings don't count")
{
	const char* quoted = R"wren(// var count, __total
/* var x = 1 /* __nested */ var y */
class A {
    static update(actor) {
        System.print("var __a _b \" var")
        System.print("""var __raw""")
    }
}
)wren";
	CHECK(FindScriptData(quoted) == "");
}

TEST_CASE("A static field is refused")
{
	const std::string found = FindScriptData("class A {\n  static update(actor) {\n    __count = 1\n  }\n}\n");
	CHECK(Mentions(found, "line 3"));
	CHECK(Mentions(found, "__count"));
}

TEST_CASE("An instance field is refused")
{
	CHECK(Mentions(FindScriptData("class A {\n  construct new() { _speed = 0 }\n}"), "instance field '_speed'"));
}

TEST_CASE("A module variable is refused, before or after a class")
{
	CHECK(Mentions(FindScriptData("var count = 0\nclass A {}"), "line 1: module variable"));
	CHECK(Mentions(FindScriptData("class A {\n}\nvar cache = []"), "line 3: module variable"));
}

TEST_CASE("Code inside a string's interpolation is read, and the string after it is not")
{
	CHECK(Mentions(FindScriptData("class A {\n  static f() { return \"n=%(__n)\" }\n}"), "__n"));
	CHECK(FindScriptData("class A {\n  static f(x) { return \"%(x.call(1)) var __no\" }\n}\n") == "");
	CHECK(Mentions(FindScriptData("class A {\n  static f(x) { return \"%(x) {\" }\n}\nvar y = 1"), "module variable"));
}
