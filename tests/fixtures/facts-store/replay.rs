// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

//! Replays a list of API replies through the Rust store's own `record`
//! (smallcatlabs/acquisition, `acquisition-store`), into a facts file.
//! `make_facts_store.py` beside this file writes the list and runs this.
//!
//!     replay <replies.json> <facts.db>
//!
//! The list is an array of `{kind, params, body, at}`. A reply the store
//! refuses stops the run: the fixture holds only what the store accepted.

use acquisition_store::{Endpoint, Store};
use serde_json::Value;

fn main() -> anyhow::Result<()> {
    let mut args = std::env::args().skip(1);
    let (Some(replies), Some(facts)) = (args.next(), args.next()) else {
        anyhow::bail!("usage: replay <replies.json> <facts.db>");
    };
    let replies: Vec<Value> = serde_json::from_slice(&std::fs::read(&replies)?)?;
    let mut store = Store::open(std::path::Path::new(&facts))?;
    let mut items = 0;
    for reply in &replies {
        let kind = reply["kind"].as_str().unwrap_or_default();
        let Some(endpoint) = Endpoint::from_job(kind, &reply["params"]) else {
            anyhow::bail!("no endpoint for {kind} {}", reply["params"]);
        };
        let at = reply["at"].as_i64().unwrap_or_default();
        let ingest = store.record(&endpoint, &reply["params"], 200, &reply["body"], at)?;
        if ingest.withheld.is_some() {
            anyhow::bail!("withheld: {kind} {}", reply["params"]);
        }
        items += ingest.items;
    }
    // One file, no write-ahead log beside it.
    store.checkpoint()?;
    println!("{} replies, {items} items", replies.len());
    Ok(())
}
