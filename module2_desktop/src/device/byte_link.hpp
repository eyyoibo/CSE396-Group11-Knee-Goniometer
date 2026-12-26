/**
 * @file byte_link.hpp
 * @brief A byte stream to a board: a serial port, the simulated board or a
 * stand-in of the tests.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_DESKTOP_DEVICE_BYTE_LINK_HPP
#define KG_DESKTOP_DEVICE_BYTE_LINK_HPP

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

/** The destructor closes it. One thread may read while another one writes. */
class ByteLink {
public:
    virtual ~ByteLink() = default;

    /** Waits at most about 0.1 s; returns the number of bytes, -1 = connection lost. */
    virtual int read(std::uint8_t *out, std::size_t capacity) = 0;

    /** Waits at most about a second; false if the bytes could not be written. */
    virtual bool write(const char *data, std::size_t length) = 0;

    /** Holds the knees at an angle, empty = automatic; false if this is a real board. */
    virtual bool setManualKnee(std::optional<double>) { return false; }

    /** The simulated person stands still or squats; false if this is a real board. */
    virtual bool setStanding(bool) { return false; }
};

/** Opens a link; may take long. Returns null and a UTF-8 text in the argument on failure. */
using ByteLinkOpener = std::function<std::unique_ptr<ByteLink>(std::string &error)>;

/** The opener of a serial port. */
ByteLinkOpener serialOpener(const std::string &port, int baud = 115200);

/** The opener of the simulated board. */
ByteLinkOpener simulatorOpener();

#endif /* KG_DESKTOP_DEVICE_BYTE_LINK_HPP */
