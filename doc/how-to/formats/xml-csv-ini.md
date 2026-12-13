# Work with XML, CSV and Unreal INI files

Use this guide to find your data in a Document read from XML, CSV or Unreal INI. These Formats have
a fixed shape, which this guide shows.

## XML

```cpp
#include <bq/format/xml.hpp>

auto const xml = bq::xml.read(R"(<server id="1"><host>a</host><port>80</port></server>)"sv).value();
xml.as<std::string>("server/@/id"_loc);   // "1": an XML attribute
xml.as<int>("server/port"_loc);           // 80: the text of an element
```

| XML | Document |
|---|---|
| the root element | the only child of the Document root, with the element name as Key |
| an element | an Entry with the element name as Key; repeated elements are repeated Keys |
| attributes | the Entries of the first child `@` |
| text of an element without child elements | the Payload |
| text between child elements | Entries with the Key `#` |

A Document whose root has exactly one child and no Payload writes as plain XML. The Native Profile
writes any other root in a `<bq:root>` element. The Interop Profile needs exactly one root element
and keeps comments, the DOCTYPE and character references. See [XML](../../reference/formats/xml.md).

## CSV

```cpp
#include <bq/format/csv.hpp>

auto const table = bq::csv.read("name,port\na,80\nb,81\n"sv).value();
table.as<std::string>("#1/name"_loc);     // "b": row 1, column "name"

auto const raw = bq::csv.read("a,80\n"sv, {.header = false}).value();
raw.as<std::string>("#0/#1"_loc);         // "80": row 0, column 1
```

- Rows are Entries with empty Keys. Cells are the Entries of a row, with the header names as Keys.
- Without a header, cells have empty Keys too.
- Values are text. There is no type detection.

Write CSV from any Document of this shape. `separator`, `quote`, `quoting`, `line_ending` and
`bom` choose the style. See [CSV](../../reference/formats/csv.md).

## Unreal INI

```cpp
#include <bq/format/ue_ini.hpp>

auto const ini = bq::ue_ini.read("[/Script/Engine.Engine]\n+Paths=a\n+Paths=b\n"sv).value();
ini.as<std::string>(bq::single("/Script/Engine.Engine"sv) / "+Paths#1"_loc);   // "b"
ini.children("~1Script~1Engine.Engine"_loc).count("+Paths");                    // 2
```

- Each section is an Entry. Each line of a section is an Entry, in file order.
- Keys keep their operator character (`+`, `-`, `.`, `!`): `+Paths` is not `Paths`.
- Section names often contain `/`. Use `bq::single` for them, or write `/` as `~1` in a Locator.

See [Unreal INI](../../reference/formats/ue_ini.md).

## Related

- [Address Entries with Paths and Locators](../document/address-entries.md)
