#!/usr/bin/env python3
"""Generate the two-file BESSEL reset compatibility patch; never edit upstream.

Input must match pinned NeuralAmpModelerCore 0b3d3c97. Unique exact anchors
make source drift a preparation error instead of silently applying a bad patch.
"""
import pathlib
import sys


def replace_once(text, anchor, replacement):
    count = text.count(anchor)
    if count != 1:
        raise ValueError(f"expected one exact patch anchor, found {count}: {anchor[:100]!r}")
    return text.replace(anchor, replacement, 1)


def generate(source_dir, output_dir):
    source = pathlib.Path(source_dir).resolve()
    output = pathlib.Path(output_dir).resolve()
    if source == output or source in output.parents or output in source.parents:
        raise ValueError("patch output must be separate from upstream source")
    header = (source / "NAM/lstm.h").read_text()
    cpp = (source / "NAM/lstm.cpp").read_text()
    header = replace_once(header,
        "  void process_(const Eigen::Ref<const Eigen::VectorXf>& x);\n",
        "  void process_(const Eigen::Ref<const Eigen::VectorXf>& x);\n"
        "\n  // BESSEL: no allocation; storage is reserved during construction.\n"
        "  void BesselCaptureResetState() noexcept;\n"
        "  void BesselResetState() noexcept;\n")
    header = replace_once(header, "  Eigen::VectorXf _c;\n",
        "  Eigen::VectorXf _c;\n"
        "  Eigen::VectorXf _bessel_reset_hidden;\n"
        "  Eigen::VectorXf _bessel_reset_cell;\n")
    header = replace_once(header, "  int GetPrewarmSamples() override;\n",
        "  int GetPrewarmSamples() override;\n"
        "  void BesselCaptureResetState() noexcept;\n"
        "  void BesselResetState() noexcept;\n")
    cpp = replace_once(cpp, "  this->_c.resize(hidden_size);\n",
        "  this->_c.resize(hidden_size);\n"
        "  this->_bessel_reset_hidden.resize(hidden_size);\n"
        "  this->_bessel_reset_cell.resize(hidden_size);\n")
    cpp = replace_once(cpp,
        "  for (int i = 0; i < hidden_size; i++)\n    this->_c[i] = *(weights++);\n}",
        "  for (int i = 0; i < hidden_size; i++)\n    this->_c[i] = *(weights++);\n"
        "  BesselCaptureResetState();\n}")
    cpp = replace_once(cpp,
        "void nam::lstm::LSTMCell::process_(const Eigen::Ref<const Eigen::VectorXf>& x)\n",
        "void nam::lstm::LSTMCell::BesselCaptureResetState() noexcept\n"
        "{\n"
        "  std::copy_n(_xh.data() + _get_input_size(), _get_hidden_size(), _bessel_reset_hidden.data());\n"
        "  std::copy_n(_c.data(), _get_hidden_size(), _bessel_reset_cell.data());\n"
        "}\n\n"
        "void nam::lstm::LSTMCell::BesselResetState() noexcept\n"
        "{\n"
        "  std::fill_n(_xh.data(), _xh.size(), 0.0f);\n"
        "  std::copy_n(_bessel_reset_hidden.data(), _get_hidden_size(), _xh.data() + _get_input_size());\n"
        "  std::fill_n(_ifgo.data(), _ifgo.size(), 0.0f);\n"
        "  std::copy_n(_bessel_reset_cell.data(), _get_hidden_size(), _c.data());\n"
        "}\n\n"
        "void nam::lstm::LSTMCell::process_(const Eigen::Ref<const Eigen::VectorXf>& x)\n")
    cpp = replace_once(cpp, "int nam::lstm::LSTM::GetPrewarmSamples()\n",
        "void nam::lstm::LSTM::BesselCaptureResetState() noexcept\n"
        "{\n  for (auto& cell : _layers) cell.BesselCaptureResetState();\n}\n\n"
        "void nam::lstm::LSTM::BesselResetState() noexcept\n"
        "{\n  for (auto& cell : _layers) cell.BesselResetState();\n"
        "  std::fill_n(_input.data(), _input.size(), 0.0f);\n"
        "  std::fill_n(_output.data(), _output.size(), 0.0f);\n}\n\n"
        "int nam::lstm::LSTM::GetPrewarmSamples()\n")
    # Generate only after every anchor has been validated.
    target = output / "NAM"
    target.mkdir(parents=True, exist_ok=True)
    (target / "lstm.h").write_text(header)
    (target / "lstm.cpp").write_text(cpp)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: patch-nam-lstm.py source_dir output_dir")
    try:
        generate(sys.argv[1], sys.argv[2])
    except (OSError, ValueError) as error:
        raise SystemExit(f"NAM LSTM compatibility patch failed: {error}")
