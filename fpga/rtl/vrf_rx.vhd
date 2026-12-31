library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.dsp_pkg.all;

-- One radio clock domain. The ADC cannot be stopped by downstream backpressure.
-- Keep the packet being read intact and count rejected groups instead.
entity vrf_rx is
    port (clk, rst, running : in std_logic;
          mode_i : in std_logic_vector(31 downto 0);
          ticks : in std_logic_vector(63 downto 0);
          valid_i : in std_logic;
          data_i : in std_logic_vector(31 downto 0);
          ready_i : in std_logic;
          valid_o, last_o : out std_logic;
          data_o : out std_logic_vector(31 downto 0));
end entity;

architecture rtl of vrf_rx is
    subtype power is unsigned(47 downto 0);
    type ram is array(0 to nfft-1) of power;
    signal peaks, result : ram;
    attribute ram_style : string;
    attribute ram_style of peaks, result : signal is "block";
    signal previous_peak : power;
    signal cfg : std_logic_vector(31 downto 0) := (others=>'0');
    signal enabled, clear : std_logic;
    signal groups : natural range 8 to 64;
    signal stream : iq_array(0 to log_n);
    signal v : std_logic_vector(0 to log_n);
    signal rr, ii, sum : unsigned(49 downto 0);
    signal mag : power;
    signal v1, v2, v3 : std_logic;
    signal bin : unsigned(log_n-1 downto 0) := (others=>'0');
    signal frame : natural range 0 to 63 := 0;
    signal sample_index : natural range 0 to 131071 := 0;
    signal stamp, group_stamp, packet_stamp : std_logic_vector(63 downto 0);
    signal seq, dropped, packet_seq, packet_loss : unsigned(31 downto 0);
    signal busy, skipping : std_logic := '0';
    constant last_word : natural := 5+2*nfft;
    signal pos : natural range 0 to last_word := 0;
    signal word : std_logic_vector(31 downto 0);
    signal rd : power;
begin
    -- Mode can only change between acquisitions. All other codes bypass the DSP.
    process(clk) begin
        if rising_edge(clk) then
            if rst='1' then cfg <= (others=>'0');
            elsif running='0' then cfg <= mode_i;
            end if;
        end if;
    end process;
    enabled <= '1' when cfg(31 downto 3)=std_logic_vector(to_unsigned(16#56520100#/8,29)) else '0';
    clear <= rst or not running or not enabled;
    groups <= 64 when cfg(1)='1' else 8;
    pre : entity work.frontend port map(clk, clear, valid_i, cfg(0), cfg(2), data_i, v(0), stream(0));
    stages : for k in 0 to log_n-1 generate
        butterfly : entity work.fft_stage generic map(nfft/(2**(k+1)))
            port map(clk, clear, v(k), stream(k), v(k+1), stream(k+1));
    end generate;

    process(clk)
        variable count : natural;
    begin
        if rising_edge(clk) then
            if clear='1' then
                sample_index <= 0; v1 <= '0'; v2 <= '0'; v3 <= '0';
            else
                if valid_i='1' then
                    if sample_index=0 then stamp <= ticks; end if;
                    count := groups*nfft;
                    if cfg(0)='1' then count := count*2; end if;
                    if sample_index=count-1 then sample_index <= 0;
                    else sample_index <= sample_index+1;
                    end if;
                end if;
                v1 <= v(log_n); v2 <= v1; v3 <= v2;
                rr <= unsigned(stream(log_n).re * stream(log_n).re);
                ii <= unsigned(stream(log_n).im * stream(log_n).im);
                sum <= rr + ii;
                -- Round once to the VRF1 Q42 power scale after both squares.
                if cfg(0)='1' then mag <= resize(shift_right(sum+2,2),48);
                else mag <= resize(shift_right(sum+8,4),48);
                end if;
            end if;
        end if;
    end process;

    -- Synchronous read ports. Pre-fetch the bin for the next valid magnitude.
    -- Across an input gap the write address has already advanced.
    process(clk)
        variable next_bin : unsigned(bin'range);
    begin
        if rising_edge(clk) then
            if clear='0' and v2='1' then
                next_bin := bin;
                if v3='1' then next_bin := bin+1; end if;
                previous_peak <= peaks(to_integer(next_bin));
            end if;
            -- Header word 5 primes bin 0. Only an accepted high word
            -- advances the read port, so either half can stall indefinitely.
            if busy='1' and ready_i='1' and pos>=5 and pos<last_word and pos mod 2=1 then
                rd <= result(pos/2-2);
            end if;
        end if;
    end process;

    process(clk)
        variable peak : power;
        variable addr : natural;
        variable reject_group : std_logic;
    begin
        if rising_edge(clk) then
            if clear='1' then
                bin <= (others=>'0'); frame <= 0; busy <= '0'; pos <= 0;
                seq <= (others=>'0'); dropped <= (others=>'0'); skipping <= '0';
            else
                if busy='1' and ready_i='1' then
                    if pos=last_word then busy <= '0'; pos <= 0;
                    else pos <= pos+1;
                    end if;
                end if;
                if v3='1' then
                    if frame=0 and bin=0 then group_stamp <= stamp; end if;
                    peak := mag;
                    if frame/=0 then
                        if previous_peak>mag then peak := previous_peak; end if;
                    end if;
                    peaks(to_integer(bin)) <= peak;
                    bin <= bin+1;
                    if bin=nfft-1 then frame <= (frame+1) mod 64; end if;
                    if frame=groups-1 then
                        reject_group := skipping;
                        if bin=0 then reject_group := busy; skipping <= busy; end if;
                        addr := to_integer(reverse_bits(bin) xor to_unsigned(nfft/2,log_n));
                        if reject_group='0' then result(addr) <= peak; end if;
                        if bin=nfft-1 then
                            seq <= seq+1; frame <= 0;
                            if reject_group='1' then dropped <= dropped+1;
                            else
                                busy <= '1'; packet_seq <= seq; packet_loss <= dropped;
                                packet_stamp <= group_stamp;
                            end if;
                        end if;
                    end if;
                end if;
            end if;
        end if;
    end process;

    -- Little-endian VRF1 words. The FFT bins are shifted to ascending RF frequency.
    with pos select word <=
        x"31465256" when 0,
        x"010A" & std_logic_vector(to_unsigned(groups,8)) & cfg(7 downto 0) when 1,
        std_logic_vector(packet_seq) when 2,
        packet_stamp(31 downto 0) when 3,
        packet_stamp(63 downto 32) when 4,
        std_logic_vector(packet_loss) when 5,
        std_logic_vector(rd(31 downto 0)) when others;
    valid_o <= valid_i when enabled='0' else busy and not clear;
    last_o <= '1' when enabled='1' and busy='1' and pos=last_word and clear='0' else '0';
    data_o <= data_i when enabled='0' else
              x"0000" & std_logic_vector(rd(47 downto 32)) when pos>=6 and pos mod 2=1 else word;
end architecture;
