"""Tests for synthetic telemetry generation and parser compatibility."""

import pytest

from shared.packet_parser import PacketParser
from shared.synthetic_data_generator import (
    GeneratorConfig,
    SyntheticDataGenerator,
)


def test_generated_packet_round_trips_through_parser() -> None:
    generator = SyntheticDataGenerator(
        GeneratorConfig(noise_std=0.0, left_right_offset=0.0),
        seed=7,
    )
    angle = generator.generate_angle(0.75)
    frame = generator.build_packet(
        seq=12,
        timestamp_ms=1500,
        left_count=generator.angle_to_counts(angle),
        right_count=generator.angle_to_counts(angle),
        left_angle=angle,
        right_angle=angle,
    )

    packet = PacketParser().parse(frame)

    assert len(frame) == 28
    assert packet is not None
    assert packet.sequence_number == 12
    assert packet.timestamp_ms == 1500
    assert packet.left_angle == pytest.approx(angle, abs=1e-5)
    assert packet.right_angle == pytest.approx(angle, abs=1e-5)


def test_corrupted_generated_packet_is_rejected() -> None:
    generator = SyntheticDataGenerator(seed=2)
    frame = bytearray(generator.build_packet(1, 100, 0, 0, 10.0, 10.0))
    frame[18] ^= 0x01

    assert PacketParser().parse(bytes(frame)) is None


def test_fixed_seed_produces_deterministic_angles() -> None:
    config = GeneratorConfig()
    first = SyntheticDataGenerator(config, seed=42)
    second = SyntheticDataGenerator(config, seed=42)

    assert [first.generate_angle(t) for t in (0.0, 0.1, 0.2)] == [
        second.generate_angle(t) for t in (0.0, 0.1, 0.2)
    ]


def test_angles_follow_squat_cycle_without_noise() -> None:
    generator = SyntheticDataGenerator(
        GeneratorConfig(min_angle=10.0, max_angle=90.0, noise_std=0.0),
        seed=1,
    )

    assert generator.generate_angle(0.0) == pytest.approx(10.0)
    assert generator.generate_angle(1.0) == pytest.approx(90.0)
