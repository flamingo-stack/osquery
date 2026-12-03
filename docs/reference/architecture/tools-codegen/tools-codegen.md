# Tools Codegen

Tools Codegen is the Python-based generation pipeline that turns osquery table specification files into two related outputs:

- C++ virtual-table implementation files, generated from `.table` specifications and templates.
- A structured JSON description of the table API, including platform categories, columns, foreign keys, profiles, examples, and denylist status.

The module is located in `tools/codegen/` and is composed of the table-specification model in [`gentable.py`](https://github.com/flamingo-stack/osquery/blob/main/tools/codegen/gentable.py) and the API-documentation generator in [`genapi.py`](https://github.com/flamingo-stack/osquery/blob/main/tools/codegen/genapi.py).

## Purpose and Scope

Tools Codegen provides a single interpretation of table specifications for both generated C++ code and API metadata. A specification is executed as Python syntax, using the declarations exposed by `gentable.py`. The resulting state is then validated and rendered through a selected template. The same specification tree can also be parsed by `genapi.py` to produce table metadata without generating C++.

This design keeps the following concerns together:

- Schema declarations, SQL affinities, C++ types, column options, and foreign keys.
- Platform-specific columns and canonical platform names.
- Validation of table names, implementation functions, reserved column names, event-table requirements, and incompatible attributes.
- Template rendering for normal, typed-row, foreign, and denylisted implementations.
- Stable API serialization with compact inline objects inside otherwise indented JSON.
- Comparison of two API JSON files to report added or removed tables and columns.

## Architecture Overview

```mermaid
flowchart TD
    Spec[".table specification"] --> Parse["Python AST parsing"]
    Parse --> State["TableState singleton"]
    State --> Model["Column, DataType, and ForeignKey model"]
    Model --> Validate["Validation and option normalization"]
    Validate --> Templates["C++ templates"]
    Templates --> Cpp["Generated C++ table files"]
    Parse --> Api["genapi table extraction"]
    Api --> Encoder["Encoder and NoIndent serialization"]
    Encoder --> Json["Versioned or standard API JSON"]
    Json --> Diff["Optional API diff"]
```

## Module Components

### Table Specification Model

The table specification model is implemented in [`gentable.py`](https://github.com/flamingo-stack/osquery/blob/main/tools/codegen/gentable.py).

- `DataType` pairs an osquery SQL affinity with the C++ type used by generated code. The built-in type declarations include text-like, integer, unsigned integer, floating-point, and blob representations.
- `Column` describes one table column, including its name, data type, description, aliases, supported platforms, notes, and option values.
- `ForeignKey` records a loose relationship between a column in the current table and another table.
- `TableState` stores the complete specification currently being evaluated and coordinates validation, template rendering, and output writing.

The module also exposes declaration helpers such as `table_name`, `schema`, `extended_schema`, `description`, `implementation`, `attributes`, `examples`, `notes`, and `fuzz_paths`. These helpers mutate the process-wide `table` instance, which is a `TableState` singleton.

### API Generator

The API generator is implemented in [`genapi.py`](https://github.com/flamingo-stack/osquery/blob/main/tools/codegen/genapi.py).

- `Encoder` extends `json.JSONEncoder` so selected nested objects can be rendered without the normal indentation introduced by the outer JSON document.
- `gen_spec` executes a parsed table specification and extracts its schema, foreign keys, implementation function, description, attributes, and examples.
- `gen_api` walks the specifications directory, groups tables by platform, attaches optional profile data, and marks denylisted tables.
- `gen_api_json` wraps generated categories in the API document template containing `tables` and an empty `events` list.
- `gen_diff` compares two API documents and prints table and column additions or removals.

## Table Specification Lifecycle

A normal table generation run follows this sequence:

```mermaid
sequenceDiagram
    participant CLI as "gentable CLI"
    participant Spec as "Table spec"
    participant State as "TableState"
    participant Template as "Template engine"
    participant File as "Generated file"

    CLI->>Spec: Parse Python syntax
    Spec->>State: Declare name, schema, attributes, and implementation
    CLI->>State: Apply denylist and output mode
    State->>State: Validate options and invariants
    State->>Template: Render selected template
    Template->>File: Write C++ output
```

The API generation path reuses the specification declarations but extracts metadata rather than invoking `TableState.generate`:

```mermaid
flowchart LR
    Files["Specification files"] --> Walk["Directory walk"]
    Walk --> Platform["Platform category"]
    Walk --> Ast["AST parse and execution"]
    Ast --> SpecData["Table metadata"]
    SpecData --> Profile["Optional profile data"]
    SpecData --> Deny["Denylist status"]
    Profile --> Categories["Category list"]
    Deny --> Categories
    Categories --> Output["JSON API document"]
```

## `gentable.py` Responsibilities

### Data Types and SQL Affinity

`DataType` represents the two type systems that must agree during generation:

- The SQL affinity emitted in API metadata and used by osquery table handling.
- The C++ type used by generated implementation code.

The built-in declarations include `TEXT`, `DATE`, and `DATETIME` as text-affinity values; `INTEGER`, `BIGINT`, and `UNSIGNED_BIGINT` as integer values; `DOUBLE` as a floating-point value; and `BLOB` as binary data. The `__repr__` implementation returns the affinity name, which allows metadata conversion to produce the expected API type string.

### Column and Foreign-Key Declarations

`Column` preserves schema details used by both generators. Keyword arguments are retained as column options, while aliases, supported platforms, and notes remain available to templates and documentation tooling.

`ForeignKey` stores `column` and `table` names. Foreign keys are kept in the same `TableState.schema` list as columns and are separated by the `columns()` and `foreign_keys()` accessors.

### Stateful Specification Evaluation

`TableState` tracks:

- Identity: table name, aliases, description, notes, and examples.
- Implementation: source implementation path, function name, and optional class name.
- Schema: columns and foreign keys.
- Generation flags: column options, aliases, generator mode, and strongly typed rows.
- Table attributes: event subscriber, user data, cacheability, utility status, and kernel requirements.

Because the state is a singleton, a specification is expected to establish the state for the table it defines. The command-line entry point parses one `.table` file per invocation and then renders the resulting state.

### Platform-Aware Schemas

`extended_schema` adds columns only for a declared platform set. When the current platform is not included, the column receives the `hidden` option. Platform constants distinguish Windows, Linux, POSIX, and Darwin targets. This allows one specification to describe portable and platform-specific portions of a table while preserving a common schema representation.

### Validation and Invariants

Before rendering, `TableState.generate` performs several checks and normalization steps:

1. Only known column options are converted to `ColumnOptions` expressions.
2. Collation values must be in the supported collation list.
3. The presence of any recognized option sets the table-level option flag.
4. Event subscribers force generator behavior.
5. Strongly typed row attributes set the corresponding template flag.
6. Cacheable tables cannot also use generator behavior.
7. A table must have both a name and an implementation function.
8. Reserved column names such as `n` and `index` are rejected.
9. Event subscribers must use an `_events` suffix, contain a `time` column, and use `BIGINT` for that column.

Invalid specifications terminate generation rather than producing incomplete C++ output.

### Template Selection

The command-line interface selects a template based on flags:

- The default template generates a regular implementation.
- `--header` selects the typed-row template.
- `--foreign` selects the foreign-table template.
- A denylisted table uses the denylist template unless denylist processing is disabled.

`setup_templates` loads `.in` files into the module-level template registry. `TableState.generate` supplies normalized names, schema columns, implementation information, attributes, aliases, and generation flags to the selected template.

## `genapi.py` Responsibilities

### JSON Encoding

`Encoder` supports `NoIndent`, a wrapper used for selected column, foreign-key, and profile values. During encoding, wrapped values are replaced by UUID markers, serialized without the outer indentation, and then substituted back into the generated document. This produces readable top-level JSON while keeping compact nested records.

When a `NoIndent` value contains a `DataType`, `NoIndent` converts that object to its affinity string before serialization. Other unsupported objects are delegated to the standard JSON encoder.

### API Document Shape

The generated document follows the module's API template:

```json
{
  "tables": [],
  "events": []
}
```

The `tables` value contains platform categories. Each category has a stable platform key, a canonical display name, and a list of table specifications. Each table record can include:

- `name`
- `columns`
- `foreign_keys`
- `function`
- `description`
- `attributes`
- `examples`
- `profile`
- `denylisted`

The `events` collection is currently emitted as an empty list by the template.

### Directory Walk and Filtering

`gen_api` recursively walks the supplied tables directory. It skips hidden files, files whose names begin with `example`, the `denylist` file, `CMakeLists.txt`, and specifications under the `kernel` platform directory. Platform directory names are mapped through `CANONICAL_PLATFORMS` before being emitted in API metadata.

A top-level `denylist` file is loaded when present. Each table is marked with the result of `is_denylisted`, allowing consumers to distinguish available specifications from tables intentionally excluded from normal output.

### API Diffs

`gen_diff` loads an older and newer API JSON document, indexes tables by category and table name, and reports:

- Newly added tables.
- Removed tables.
- Newly added columns.
- Removed columns.

The output is formatted as Markdown-friendly text. It is intended as a quick compatibility review rather than a complete schema migration system.

## Command-Line Interfaces

### C++ Table Generation

The `gentable.py` command accepts a specification and output path:

```bash
python3 tools/codegen/gentable.py [--debug] [--disable-denylist] [--header] [--foreign] [--templates PATH] SPEC_FILE OUTPUT
```

`SPEC_FILE` must end in `.table`. The output path is created as needed, and the generated content is written after validation and template rendering.

### API Generation

The `genapi.py` command generates API JSON from a specifications directory:

```bash
python3 tools/codegen/genapi.py [--debug] [--tables PATH] [--profile PATH] [--diff] [--output] [--directory PATH] [API_OLD API_NEW]
```

Operational modes are:

- Standard mode: print the API JSON to standard output.
- `--output`: write a version-tagged JSON file based on `git describe --tags HEAD`.
- `--profile PATH`: load and attach JSON profile data keyed by platform and table name.
- `--diff API_OLD API_NEW`: compare two API documents and exit after printing changes.

The generator reports missing table or profile paths through the logging system and exits before attempting to process invalid input. Profile JSON parsing failures are also reported as errors.

## Error Handling and Operational Considerations

Tools Codegen uses logging for debug and input-path failures, while specification validation errors are printed and terminate the current process. Run generation with `--debug` to inspect template loading, declaration processing, and output paths.

The generated output depends on the current platform for platform filtering and denylist matching. When adding or changing a table specification, verify the behavior for the intended build target, especially when using `extended_schema`, event attributes, collations, or cacheability.

The table specification is executed as Python code after AST parsing. Consequently, specifications must use the declaration API expected by `gentable.py`, and changes to that API can affect every table generator and API-generation run.

## Relationship to the Wider osquery Build

Tools Codegen sits between declarative table specifications and the compiled osquery table plugins. The generated C++ files implement the functions named by each specification, while the generated JSON describes the public table surface for tooling and API consumers. The code generator itself does not provide runtime query execution, event delivery, database storage, or platform collection logic; those responsibilities belong to the generated implementations and the osquery runtime modules that consume them.

## Maintenance Guidance

When changing this module:

- Keep SQL affinities and C++ types synchronized in `DataType` declarations.
- Add new column options only when the corresponding runtime `ColumnOptions` behavior exists.
- Update validation when introducing new table attributes or template flags.
- Preserve the API JSON shape unless all consumers of the generated metadata are updated.
- Test both normal generation and API extraction for representative platform-specific, event, foreign, denylisted, and strongly typed tables.
- Treat generated files as build artifacts; make source changes in specifications, templates, or generator code instead of editing generated output directly.
