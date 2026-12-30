## RDS station name (first test), FM to a headset

- **RDS station name:** on broadcast FM, the radio now decodes RDS. Once a station's name has come through cleanly, it
  replaces "Broadcast FM" on the Home screen. A name takes a few seconds to appear, and it shows only on stations that
  send RDS.
  - **Checking whether your radio's FM chip has RDS:** on the Debug page, the radio's view shows `bcast_rds`, the
    number of RDS groups received, and `bcast_ps`, the name. On a station that sends RDS, `bcast_rds` should climb by
    about 11 a second. If it stays at 0, this FM chip doesn't decode RDS.
- **Broadcast FM with a Bluetooth headset:** the radio's speaker now goes quiet while FM plays to the headset, as it
  does for other receive, unless **Settings > Bluetooth > Radio speaker too** is on. FM in the headset is at
  phone-call quality: the Bluetooth module only offers its hands-free voice link.
