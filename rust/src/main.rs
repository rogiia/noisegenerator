use std::io::{self, Write};

fn main() -> Result<(), io::Error> {
    let mut stdout = io::stdout().lock();

    stdout.write_all(b"RIFF")?;
    stdout.write_all(&4u8.to_le_bytes())?;
    stdout.write_all(b"WAVE")?;

    Ok(())
}
