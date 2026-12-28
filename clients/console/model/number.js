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

/*  A NUMBER AS SOMEBODY TYPES IT, AND AS THEY READ IT (proofread 2026-12-28,
    W12). The page's numbers were `type="number"` boxes, which go by the
    browser's language and not by the hand: an English one drops the comma as it
    is typed, so -3,5 dB was shown and sent as -35, and any of them drops the
    point in a box of whole numbers. They are text boxes marked `data-number`,
    read here - the comma and the point alike, as the window reads its own
    (client/model/TimeText) and as a time is read (model/time.js). */

/*  THE READER'S OWN DECIMAL SIGN, asked of the browser once: a French one shows
    -3,5 as its number boxes did. What is sent has a point whatever this says. */
export const reader = { sign: (1.5).toLocaleString().charAt(1) === "," ? "," : "." };

/** What was typed, as a number: `-3.5`, `-3,5`, `,5`, `7.`, `1e3`. NaN for anything else, nothing typed included. */
export function typedNumber(text) {
  const plain = String(text).trim().replace(/^\u2212/, "-").replace(",", ".");

  return /^[+-]?(\d+\.?\d*|\.\d+)(e[+-]?\d+)?$/i.test(plain) ? Number(plain) : NaN;
}

/** A value of the tree, or a number about to be sent, as a box shows it to this reader. */
export function numberShown(value) {
  return String(value).replace(".", reader.sign);
}

/*  WHICH KEYS A KEYBOARD ON GLASS OFFERS: digits and the decimal sign - but
    Apple's has no minus among them, so a number that can go below nought asks
    for the whole keyboard there, or -20 dB could not be typed at all. */
export function keypadFor(range, from = typeof navigator === "undefined" ? {} : navigator) {
  const apple = /iPhone|iPad|iPod/.test(from.userAgent || "")
                  || (from.platform === "MacIntel" && from.maxTouchPoints > 1);

  return apple && !(range && Number(range.MIN) >= 0) ? "text" : "decimal";
}
