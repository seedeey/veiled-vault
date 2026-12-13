# Veiled Vault, confidential closest-guess game

Zama Developer Program Mainnet Season 5, Confidential Gaming.
Deadline Dec 14, 2026 23:59 AOE, which is Dec 15, 12:59 WAT.
Prize pool 5,000 cUSDT, 1st 2,500, 2nd 1,500, 3rd 1,000.
Official: https://www.zama.org/post/zama-developer-program-mainnet-season-5-confidential-gaming
Submit: https://forms.zama.org/zama-developer-program-mainnet-season-5-confidential-gaming

## Game
1. Anyone starts a round. Vault number 1 to 100 drawn encrypted, FHE.randEuint32.
2. Each player seals one guess, encrypted in browser, externalEuint32.
3. Contract computes exact, distance, hint on encrypted data.
4. Hint private, only guesser can decrypt it.
5. After deadline, reveal. Number and distances publicly decryptable. Closest wins.

Why FHE: transparent chain makes number and guesses public, players copy leader.

## Demo
Open frontend/index.html. Demo labelled simulation. Real confidentiality is contract.

## Deploy Sepolia, user wallet
npm install, then PRIVATE_KEY with Sepolia test wallet only, npm run deploy:sepolia.
Put address in frontend, host frontend, push GitHub. Faucet Sepolia ETH first.
