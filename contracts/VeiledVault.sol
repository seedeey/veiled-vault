// SPDX-License-Identifier: BSD-3-Clause-Clear
pragma solidity ^0.8.24;

import {FHE, ebool, euint32, externalEuint32} from "@fhevm/solidity/lib/FHE.sol";
import {ZamaEthereumConfig} from "@fhevm/solidity/config/ZamaConfig.sol";

/// @title Veiled Vault
/// @notice Closest-guess game. The vault number (1-100), every guess, every
/// distance and every hint stay encrypted while the round is live.
/// A transparent chain cannot run this: players would read the vault number
/// and copy the closest guess. Here only the guesser can decrypt their own
/// hint (0 exact, 1 vault is higher, 2 vault is lower), and the vault number
/// becomes publicly decryptable only after the deadline.
contract VeiledVault is ZamaEthereumConfig {
    struct Round {
        euint32 secret; // 1..100, encrypted
        uint64 deadline;
        bool revealed;
        address[] players;
    }
    struct Entry {
        euint32 guess;
        euint32 distance; // |guess-secret|, encrypted
        euint32 hint; // 0 exact, 1 higher, 2 lower, encrypted, guesser only
        ebool exact;
        bool entered;
    }

    uint256 public roundCount;
    mapping(uint256 => Round) private _rounds;
    mapping(uint256 => mapping(address => Entry)) private _entries;

    event RoundStarted(uint256 indexed roundId, uint64 deadline);
    event GuessSealed(uint256 indexed roundId, address indexed player);
    event RoundRevealed(uint256 indexed roundId);

    function startRound(uint64 durationSeconds) external returns (uint256 roundId) {
        require(durationSeconds >= 60 && durationSeconds <= 7 days, "duration");
        roundId = roundCount++;
        Round storage r = _rounds[roundId];
        // randEuint32(100) is [0,100), shift to 1..100, still encrypted.
        r.secret = FHE.add(FHE.randEuint32(100), FHE.asEuint32(1));
        FHE.allowThis(r.secret);
        r.deadline = uint64(block.timestamp) + durationSeconds;
        emit RoundStarted(roundId, r.deadline);
    }

    function sealGuess(uint256 roundId, externalEuint32 encGuess, bytes calldata inputProof) external {
        Round storage r = _rounds[roundId];
        require(r.deadline != 0 && block.timestamp < r.deadline && !r.revealed, "closed");
        Entry storage e = _entries[roundId][msg.sender];
        require(!e.entered, "one guess");

        euint32 guess = FHE.fromExternal(encGuess, inputProof);
        // Clamp into 1..100 without revealing the guess.
        ebool tooLow = FHE.lt(guess, FHE.asEuint32(1));
        ebool tooHigh = FHE.gt(guess, FHE.asEuint32(100));
        guess = FHE.select(tooLow, FHE.asEuint32(1), guess);
        guess = FHE.select(tooHigh, FHE.asEuint32(100), guess);

        ebool secretHigher = FHE.gt(r.secret, guess);
        ebool exact = FHE.eq(guess, r.secret);
        euint32 distance = FHE.select(
            secretHigher, FHE.sub(r.secret, guess), FHE.sub(guess, r.secret)
        );
        euint32 hint = FHE.select(exact, FHE.asEuint32(0),
            FHE.select(secretHigher, FHE.asEuint32(1), FHE.asEuint32(2)));

        e.guess = guess; e.distance = distance; e.hint = hint; e.exact = exact;
        e.entered = true;
        r.players.push(msg.sender);

        FHE.allowThis(guess); FHE.allowThis(distance);
        FHE.allowThis(hint); FHE.allowThis(exact);
        FHE.allow(hint, msg.sender); // private hint, only the guesser
        FHE.allow(exact, msg.sender);
        emit GuessSealed(roundId, msg.sender);
    }

    function revealRound(uint256 roundId) external {
        Round storage r = _rounds[roundId];
        require(r.deadline != 0 && block.timestamp >= r.deadline && !r.revealed, "not yet");
        r.revealed = true;
        FHE.makePubliclyDecryptable(r.secret);
        for (uint256 i = 0; i < r.players.length; i++) {
            Entry storage e = _entries[roundId][r.players[i]];
            FHE.makePubliclyDecryptable(e.distance);
            FHE.makePubliclyDecryptable(e.exact);
        }
        emit RoundRevealed(roundId);
    }

    function getRound(uint256 roundId) external view
        returns (uint64 deadline, bool revealed, uint256 playerCount)
    {
        Round storage r = _rounds[roundId];
        return (r.deadline, r.revealed, r.players.length);
    }
    function playersOf(uint256 roundId) external view returns (address[] memory) {
        return _rounds[roundId].players;
    }
    function secretHandle(uint256 roundId) external view returns (euint32) {
        return _rounds[roundId].secret;
    }
    function myHint(uint256 roundId, address player) external view returns (euint32) {
        return _entries[roundId][player].hint;
    }
    function distanceHandle(uint256 roundId, address player) external view returns (euint32) {
        return _entries[roundId][player].distance;
    }
    function hasEntered(uint256 roundId, address player) external view returns (bool) {
        return _entries[roundId][player].entered;
    }
}
