// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace flat::phone {
class GameLibrary;

// Android's C library is patient with programs made for an older Android, and ends newer ones for the same slip. It goes by
// this app's age, not by the opened game's. So these games get the patience of their time back:
//
// - Made for Android 8.1 or older: a lock may be used again after it was destroyed.
// - For Android 7.1 or older: a thread that is gone may still be named (to wait for it, to send it a signal).
// - For Android 6 or older: a signal does not wake whoever waits for a semaphore.
void set_age(int android);  // of the game, before its code runs
int age();
void adapt_rules(const GameLibrary&);

// OpenSSL 1.1.1b to 1.1.1h, which is in Unreal's games of 2020 and 2021, checks the signature of a return address a step too early in
// one of its functions. No headset's processor looks at signatures; newer phones' do, and end the game when it first speaks to
// certain servers. OpenSSL takes what the processor can do from OPENSSL_armcap: without the vector unit it goes another way there.
// `capabilities` are the kernel's (AT_HWCAP). Empty where nothing has to be said.
std::string openssl_capabilities(unsigned long capabilities);
void spare_openssl();  // before the game's libraries are loaded
}  // namespace flat::phone
