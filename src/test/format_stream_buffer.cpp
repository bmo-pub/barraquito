#include <bq/format/detail/stream_buffer.hpp>

#include <boost/test/unit_test.hpp>

#include <cstddef>

BOOST_AUTO_TEST_SUITE(format_stream_buffer)

using bq::format::detail::stream_buffer_lease;

constexpr std::size_t mib = std::size_t(1) << 20;

BOOST_AUTO_TEST_CASE(a_later_lease_on_the_thread_gets_the_buffer_back) {
    void const* first_data = nullptr;
    {
        stream_buffer_lease lease;
        lease.buffer().reserve(mib / 2);
        first_data = lease.buffer().data();
    }
    stream_buffer_lease lease;
    BOOST_TEST(lease.buffer().capacity() >= mib / 2);
    BOOST_TEST(static_cast<void const*>(lease.buffer().data()) == first_data);
    BOOST_TEST(lease.buffer().size() == 0u);
}

BOOST_AUTO_TEST_CASE(a_nested_lease_gets_a_new_buffer) {
    stream_buffer_lease outer;
    outer.buffer().reserve(1024);
    stream_buffer_lease inner;
    BOOST_TEST(inner.buffer().capacity() == 0u);
    inner.buffer().reserve(1024);
    BOOST_TEST(static_cast<void const*>(inner.buffer().data()) !=
               static_cast<void const*>(outer.buffer().data()));
}

BOOST_AUTO_TEST_CASE(a_buffer_of_1_mib_is_kept) {
    {
        stream_buffer_lease lease;
        lease.buffer().reserve(mib);
    }
    stream_buffer_lease lease;
    BOOST_TEST(lease.buffer().capacity() >= mib);
}

BOOST_AUTO_TEST_CASE(a_buffer_grown_above_1_mib_is_not_kept) {
    {
        stream_buffer_lease lease;
        lease.buffer().reserve(mib + 1);
    }
    stream_buffer_lease lease;
    BOOST_TEST(lease.buffer().capacity() == 0u);
}

BOOST_AUTO_TEST_SUITE_END()
