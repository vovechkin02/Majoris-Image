# X11 named color data

`src/worker/x11-colors.inc` is a normalized data-only extraction of the X.Org
`rgb.txt` table (`$Xorg: rgb.txt,v 1.3 2000/08/17 19:54:00 cpqbld Exp $`),
provided by Debian's x11-common package. Names are folded to lowercase and
whitespace aliases are deduplicated, then sorted for binary lookup. The values
are unchanged. No X server, X11 library or host color database is needed at runtime.

The historical X11 RGB table is distributed under the X Consortium permission
notice (see https://sources.debian.org/src/emacs20/20.5a-1.99/etc/rgb.txt and
https://xorg.freedesktop.org/archive/current/doc/xorg-docs/License.html).

Copyright (C) 1994 X Consortium

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
X CONSORTIUM BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of the X Consortium shall not
be used in advertising or otherwise to promote the sale, use or other
 dealings in this Software without prior written authorization from the
X Consortium.
