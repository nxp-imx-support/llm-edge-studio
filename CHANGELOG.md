# Changelog

All notable changes to LLM Edge Studio will be documented in this file.

## [2.3.0] - 2026-11-20 (Q4 2026)

**BSP Version Compatibility:** LF6.18.54_2.2.0

### Added
- **Cancel inference support** - Ability to cancel ongoing inference operations
- **AAF connector systemd restart** - Automatic connector restart on failure

### Changed
- **Token parameter update** - Replaced `generate_max_tokens` with `max_completion_tokens` for connector compatibility

### Fixed
- **Connector compatibility** - Fixed token parameter naming for AAF connector

### Known Issues
- **Ara240 with FRDM i.MX 8M Plus boot failures** - FRDM i.MX 8M Plus Ara240 initialization may fail or freeze the boot-up process if PCIe ASPM is not disabled. *Workaround:* Install Q4 BSP 6.18.54_2.2.0, stop at U-Boot, append `pcie_aspm=off` to `mmcargs`, save with `saveenv`, and continue boot.
- **FRDM i.MX 8MP, FRDM i.MX 95, and FRDM i.MX 95 Pro freeze after firmware upgrade** - After updating ARA240 firmware and rebooting, the board freezes during boot. *Workaround:* Power-cycle the board after firmware upgrade.
- **Model load stalls at ~95%** - When loading a model, the progress bar may halt around 95% and never complete. This can occur when switching between applications without proper cleanup. *Workaround:* Reboot the system before switching between VLM and LLM Edge Studio applications. Ensure Internet access and correct system time before loading models.
- **Qwen2.5-Coder-1.5B overflow error** - The eIQ AAF Connector encounters OverflowError: out of range integral type conversion attempted for the Qwen2.5-Coder-1.5B model. *Workaround:* Edit /usr/share/eiq/aaf-connector/server_config.json: set temperature=0.1, top_p=0.0, top_k=1, then relaunch connector.

## [2.2.0] - 2026-05-07 (Q3 2026)

**BSP Version Compatibility:** LF6.18.37_2.1.0

### Added
- **Model configuration parameters** - Support for llm_params injection applied before each request
- **Customizable llm_params for Qwen Coder** - Tailored defaults to properly support the Qwen Coder Model
- **Model configuration dialog** - Exposed llm_params configuration through GUI

### Changed
- **RT-SDK 3.0 compatibility** - Updated fetch_models script to align with RT-SDK 3.0 path changes

### Known Issues
- **Ara240 with FRDM i.MX 8M Plus boot failures** - FRDM i.MX 8M Plus Ara240 initialization may fail or freeze the boot-up process if PCIe ASPM is not disabled. *Workaround:* Install Q3 BSP 6.18.37_2.1.0, stop at U-Boot, append `pcie_aspm=off` to `mmcargs`, save with `saveenv`, and continue boot.
- **FRDM i.MX 8MP, FRDM i.MX 95, and FRDM i.MX 95 Pro freeze after firmware upgrade** - After updating ARA240 firmware and rebooting, the board freezes during boot. *Workaround:* Power-cycle the board after firmware upgrade.
- **Model load stalls at ~95%** - When loading a model, the progress bar may halt around 95% and never complete. This can occur when switching between applications without proper cleanup. *Workaround:* Reboot the system before switching between VLM and LLM Edge Studio applications. Ensure Internet access and correct system time before loading models.
- **Qwen2.5-Coder-1.5B overflow error** - The eIQ AAF Connector encounters OverflowError: out of range integral type conversion attempted for the Qwen2.5-Coder-1.5B model. *Workaround:* Edit /usr/share/eiq/aaf-connector/server_config.json: set temperature=0.1, top_p=0.0, top_k=1, then relaunch connector.

## [2.1.0] - 2026-06-04 (Q2 2026)

**BSP Version Compatibility:** LF6.18.20_2.0.0

### Added
- **Qt 6.5+ QML-based UI** - Responsive user interface
- **C++ backend** - AAF Connector REST API communication
- **HTTP POST/GET with SSE streaming** - Real-time communication
- **Qwen2.5-7B-Instruct model** - Support for Qwen model
- **Real-time token streaming** - Live inference output
- **Model loading/unloading** - Progress tracking

### Changed
- **BSP version** - Updated to LF6.18.20_2.0.0

### Fixed
- **Initial bug fixes** - Stability improvements

## [2.0.0] - 2026-03-25 (Q1 2026)

**BSP Version Compatibility:** LF6.18.2_1.0.0

### Added
- **Initial release** - LLM Edge Studio
- **Application Code Hub** - Initial release
- **Qt-based GUI** - Graphical interface
- **AAF Connector integration** - Backend communication
- **Model management** - Load/unload capabilities
- **Inference support** - Basic LLM inference

### Known Issues
- **Limited model support** - Initial release
- **Basic functionality** - Core features only

---

## Version History Summary

| Version | Release Date | Quarter  | BSP Version      |
|---------|--------------|----------|------------------|
| 2.0.0   | 2026-03-25   | Q1 2026  | LF6.18.2_1.0.0   |
| 2.1.0   | 2026-06-04   | Q2 2026  | LF6.18.20_2.0.0  |
| 2.2.0   | 2026-05-07   | Q3 2026  | LF6.18.37_2.1.0  |
| 2.3.0   | 2026-11-20   | Q4 2026  | LF6.18.54_2.2.0  |

## Links

- [NXP i.MX Software](https://www.nxp.com/design/design-center/software/embedded-software/i-mx-software/embedded-linux-for-i-mx-applications-processors:IMXLINUX)
- [GoPoint for i.MX](https://www.nxp.com/design/design-center/software/i-mx-developer-resources/gopoint-for-i-mx-applications-processors:GOPOINT)
- [Ara240 User Guide](https://www.nxp.com/docs/en/user-guide/UG10166.pdf)
