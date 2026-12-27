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

/*  AN ANSWER READ AS IT ARRIVES (audit 2026-12-27, window-2). `reply.json()`
    says nothing until the last byte, so a tree that stopped halfway looked the
    same as one still coming: `heard` is called at every piece of it, and the
    silence counted between them (model/silence.js) is the network's. */
async function wholeOf(reply, heard) {
  if (!reply.body) return reply.json();

  const reader = reply.body.getReader();
  const words = new TextDecoder();
  const pieces = [];

  for (;;) {
    const { done, value } = await reader.read();

    if (done) break;
    heard();
    pieces.push(words.decode(value, { stream: true }));
  }

  pieces.push(words.decode());
  return JSON.parse(pieces.join(""));
}

export { wholeOf };
