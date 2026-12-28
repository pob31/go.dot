/*
    This file is part of Go.dot — https://github.com/pob31/go.dot

    Copyright (C) 2026 Pierre-Olivier Boulant

    Go.dot is free software: you can redistribute it and/or modify it under the
    terms of the GNU General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later
    version. Go.dot is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
    (LICENSE, at the repository root) for more details.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

/*  A NUMBER TYPED AND SHOWN (proofread 2026-12-28, W12): the comma and the
    point alike whatever the browser speaks, and no box of the page left to the
    browser to read. The reader's sign is said here, so no case depends on the
    machine it runs on. */

import { test, afterEach } from "node:test";
import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";

import { reader, typedNumber, numberShown, keypadFor } from "../../clients/console/model/number.js";

const atFirst = reader.sign;
afterEach(() => { reader.sign = atFirst; });

test("a number is read with a comma as with a point, and nothing else is a number", () => {
  assert.equal(typedNumber("-3,5"), -3.5);
  assert.equal(typedNumber("-3.5"), -3.5);
  assert.equal(typedNumber(" \u22123,5 "), -3.5);     // the minus sign itself, pasted
  assert.equal(typedNumber(",5"), 0.5);
  assert.equal(typedNumber("7."), 7);
  assert.equal(typedNumber("+12"), 12);
  assert.equal(typedNumber("1e3"), 1000);
  assert.equal(typedNumber(0), 0);

  for (const text of ["", " ", "-", "1e", "1,2,3", "1,234.5", "1 2", "0x10", "12abc", "mixed", "Infinity", "NaN"])
    assert.ok(Number.isNaN(typedNumber(text)), JSON.stringify(text));
});

test("it is shown with the reader's own sign, and reads back as itself", () => {
  for (const [sign, shown] of [[",", "-3,25"], [".", "-3.25"]]) {
    reader.sign = sign;
    assert.equal(numberShown(-3.25), shown);
    assert.equal(numberShown(12), "12");
    assert.equal(numberShown(""), "");
    assert.equal(typedNumber(numberShown(-3.25)), -3.25);
  }
});

test("a keyboard on glass offers digits, and all its keys where Apple's digits have no minus", () => {
  const iPhone = { userAgent: "Mozilla/5.0 (iPhone; CPU iPhone OS 18_1 like Mac OS X)", platform: "iPhone", maxTouchPoints: 5 };
  const iPad = { userAgent: "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7)", platform: "MacIntel", maxTouchPoints: 5 };
  const mac = { ...iPad, maxTouchPoints: 0 };
  const android = { userAgent: "Mozilla/5.0 (Linux; Android 15)", platform: "Linux armv81", maxTouchPoints: 5 };

  for (const from of [iPhone, iPad]) {
    assert.equal(keypadFor({ MIN: -120, MAX: 12 }, from), "text");
    assert.equal(keypadFor(null, from), "text", "a row that names no least may go below nought");
    assert.equal(keypadFor({ MIN: 0 }, from), "decimal");
  }

  for (const from of [mac, android, {}]) assert.equal(keypadFor({ MIN: -120 }, from), "decimal");
});

test("no box of the page is a number box, which reads by the browser's language", () => {
  const page = new URL("../../clients/console/", import.meta.url);
  const files = readdirSync(page, { recursive: true }).map(String).filter((name) => /\.(js|html)$/.test(name));

  assert.ok(files.length > 20);

  for (const name of files) {
    const source = readFileSync(new URL(name.replace(/\\/g, "/"), page), "utf8");
    assert.doesNotMatch(source, /<input[^>]*type=["']?number|\.type\s*=\s*["']number/, name);
  }
});
