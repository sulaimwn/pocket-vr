// SPDX-License-Identifier: GPL-3.0-or-later
// The rig (app/cpp/phone/rig.h) as a program: TouchTest.java tells it line by line what fingers do, and asks what a game sees.
#include "phone/math.h"
#include "phone/rig.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace flat::phone;

int main() {
  Rig rig;
  rig.set_aspect(2.2f);
  char line[256];
  while (std::fgets(line, sizeof line, stdin)) {
    char word[64]{};
    double v[6]{};
    std::sscanf(line, "%63s %lf %lf %lf %lf %lf %lf", word, v, v + 1, v + 2, v + 3, v + 4, v + 5);
    const std::string what = word;
    const int i = int(v[0]), hand = int(v[1]);
    const auto f = [&](int k) { return float(v[k]); };
    const auto say = [](double number) {
      std::printf("%g\n", number);
      std::fflush(stdout);
    };
    if (what == "at") {  // this many nanoseconds: the head; then of each hand trigger, grip, stick, place from the eyes, and speed
      const auto s = rig.advance(std::strtoll(line + 3, nullptr, 10));
      rig.buttons_read();
      std::printf("%g %g %g", s.head.position.x, s.head.position.y, s.head.position.z);
      for (const auto& h : s.hands) {
        const auto at = rotate(inverse(s.head.orientation), h.aim.position - s.head.position);
        std::printf(" %g %g %g %g %g %g %g %g", h.trigger, h.squeeze, h.stick.x, h.stick.y, at.x, at.y, at.z, length(h.linear));
      }
      std::printf("\n");
      std::fflush(stdout);
    } else if (what == "look") rig.look(f(0), f(1));
    else if (what == "button") rig.button(Source(i), Button(hand), f(2));
    else if (what == "stick") rig.stick(Source(i), hand, f(2), f(3));
    else if (what == "hold") rig.hold(i, f(1), f(2));
    else if (what == "release") rig.release(i);
    else if (what == "reach") rig.reach(i, f(1), f(2));
    else if (what == "poke") rig.poke(f(0), f(1));
    else if (what == "pull") rig.pull(i, f(1), f(2));
    else if (what == "let") rig.let(i);
    else if (what == "begin") say(rig.begin(Move(i), hand));
    else if (what == "end") say(rig.end(Move(i), f(2), f(3), hand));
    else if (what == "cancel") rig.cancel(Move(i), hand);
    else if (what == "busy") say(rig.busy(i < 0 ? Move::count : Move(i), hand));
    else if (what == "goes") say(rig.goes(Move(i)));
    else if (what == "charges") say(rig.charges(Move(i)));
    else if (what == "move") {
      char name[64]{};
      std::sscanf(line, "%*s %63s", name);
      const auto move = move_named(name);
      say(move == Move::count ? -1 : int(move));
    } else if (what == "drop") rig.drop();
    else if (what == "guide") rig.guide(f(0), f(1));
    else if (what == "stroke") rig.stroke(i, f(1), f(2), f(3), f(4));
    else if (what == "restBlade") rig.rest_blade(i);
    else if (what == "lean") rig.lean(f(0));
    else if (what == "turn") rig.turn(i, f(1), f(2), f(3));
    else if (what == "straighten") rig.straighten(i);
    else if (what == "tap") rig.tap(f(0), f(1));
    else if (what == "recenter") rig.recenter();
    else if (what == "set") rig.set(Setting(i), f(1));
    else if (what == "letAll") rig.release_all();
    else {
      std::fprintf(stderr, "what is \"%s\"?\n", word);
      return 1;
    }
  }
}
