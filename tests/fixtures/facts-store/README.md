# A facts file

`facts-v9.db` is a store file of the Rust implementation
(`smallcatlabs/acquisition`), written by that implementation's own ingest from
the replies in `../payloads`. `tst_factsimport` imports it and compares what
arrives in the user store with those replies.

Do not edit the file by hand, and do not write one with code from this
repository: the test is only worth something while the file is what the other
implementation writes.

| File | What it is |
|---|---|
| `facts-v9.db` | The store file, at the facts schema version in its name |
| `manifest.json` | For each payload file its kind, league and id; the account; the commit of the Rust checkout that wrote the store |
| `make_facts_store.py` | Lays the payloads out as the replies of one refresh and runs `replay.rs` on them |
| `replay.rs` | Records a list of replies through `acquisition_store::Store::record` |

## Making it again

Make it again when `../payloads` changes, and when the Rust store's schema
version moves (the importer's `FACT_SCHEMA_VERSION` moves with it, and
`theFixtureIsAtTheSchemaTheImporterReads` fails until both agree):

```sh
python3 -I tests/fixtures/facts-store/make_facts_store.py <checkout of smallcatlabs/acquisition>
```

It needs `cargo` and that checkout's dependencies already in the local cargo
cache; it downloads nothing, writes nothing in the checkout, and reads no data
directory. The header of the script says which parts of the store's contents
are real replies and which are made from them.
